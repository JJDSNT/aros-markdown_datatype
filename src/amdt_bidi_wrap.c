#include "amdt_bidi_wrap.h"
#include "amdt_grow.h"
#include <stdlib.h>
#include <string.h>

struct amdt_bidi_wrapped {
    amdt_bidi_wrapped_line *lines;
    uint32_t count,capacity,width,height,fit_width;
    const amdt_display *display;
    amdt_alignment alignment;
    amdt_bidi_wrap_stats stats;
};
typedef struct {
    const amdt_bidi_shape_analysis *a;
    const amdt_bidi_shape_fonts *fonts;
    amdt_bidi_wrap_options opt;
    amdt_bidi_wrapped *w;
    amdt_view text;
    const unsigned char *flags;
    unsigned char *policy; /* indexed by boundary position */
    uint32_t guess; /* bytes of the last soft-broken line */
    unsigned char *faces;  /* font found for each grapheme, kept between probes */
} builder;
enum { ALLOW=1u, TRIM=2u };

void amdt_bidi_wrap_options_init(amdt_bidi_wrap_options *o)
{
    if(!o) return;
    memset(o,0,sizeof(*o)); o->width=640u*64u; o->line_gap=4u*64u;
    o->max_lines=o->max_probes=o->max_probe_bytes=o->max_items=o->max_glyphs=AMDT_UNLIMITED;
}
void amdt_bidi_wrap_free(amdt_bidi_wrapped *w)
{
    if(w) {
        uint32_t i;
        for(i=0;i<w->count;i++) amdt_bidi_shaped_line_free((amdt_bidi_shaped_line *)w->lines[i].shaped);
        free(w->lines); free(w);
    }
}
uint32_t amdt_bidi_wrap_count(const amdt_bidi_wrapped *w) { return w?w->count:0; }
uint32_t amdt_bidi_wrap_width(const amdt_bidi_wrapped *w) { return w?w->width:0; }
uint32_t amdt_bidi_wrap_height(const amdt_bidi_wrapped *w) { return w?w->height:0; }
uint32_t amdt_bidi_wrap_fit_width(const amdt_bidi_wrapped *w) { return w?w->fit_width:0; }
const amdt_display *amdt_bidi_wrap_display(const amdt_bidi_wrapped *w) { return w?w->display:NULL; }
uint32_t amdt_bidi_wrap_origin(const amdt_bidi_wrapped *w,uint32_t i)
{
    if(!w || i>=w->count) return 0;
    if(w->lines[i].width>=w->fit_width) return 0;
    if(w->alignment==AMDT_ALIGN_CENTER) return (w->fit_width-w->lines[i].width)/2u;
    if(w->alignment==AMDT_ALIGN_RIGHT ||
       (w->alignment==AMDT_ALIGN_DEFAULT && (w->lines[i].base_level&1)))
        return w->fit_width-w->lines[i].width;
    return 0;
}
const amdt_bidi_wrapped_line *amdt_bidi_wrap_get(const amdt_bidi_wrapped *w,uint32_t i)
{ return w && i<w->count?&w->lines[i]:NULL; }
amdt_bidi_wrap_stats amdt_bidi_wrap_statistics(const amdt_bidi_wrapped *w)
{ amdt_bidi_wrap_stats z={0}; return w?w->stats:z; }

static int cancelled(const builder *b) { return b->opt.cancel && b->opt.cancel(b->opt.cancel_context); }

static amdt_status policy_build(builder *b,const amdt_display *d)
{
    uint32_t i,j,n=(uint32_t)b->text.length;
    int previous_literal=0;
    b->policy=calloc((size_t)n+1,1);
    if(!b->policy) return AMDT_OUT_OF_MEMORY;
    for(i=1;i<=n;i++) {
        if(!(i&1023u) && cancelled(b)) return AMDT_CANCELLED;
        if((b->flags[i-1]&(AMDT_U_GRAPHEME|AMDT_U_SOFT))==(AMDT_U_GRAPHEME|AMDT_U_SOFT))
            b->policy[i]=ALLOW;
    }
    for(i=0;i<amdt_display_run_count(d);i++) {
        const amdt_display_run *r=amdt_display_get_run(d,i);
        uint32_t end=r->offset+r->length;
        if(!(i&255u) && cancelled(b)) return AMDT_CANCELLED;
        /* Inline code is indivisible at soft breaks within one literal
         * display run. No inferred break at arbitrary style boundaries. */
        if(r->flags&AMDT_DISPLAY_LITERAL) {
            if(previous_literal) b->policy[r->offset]=0;
            for(j=r->offset+1;j<end;j++) b->policy[j]=0;
            previous_literal=1;
        } else previous_literal=0;
        if((r->flags&AMDT_DISPLAY_SPACE) && r->length==1 && b->text.data[r->offset]==' ' &&
           (!r->offset || (b->flags[r->offset-1]&AMDT_U_GRAPHEME)))
            b->policy[end]|=TRIM;
    }
    return AMDT_OK;
}
static int mandatory(const char *s,uint32_t n)
{
    /* UAX #14 BK/CR/LF/NL sequences inside a bidi paragraph.
     * A provider B separator is handled separately. END can be marked
     * HARD by libunibreak even when the last EGC is an ordinary letter. */
    const unsigned char *p=(const unsigned char *)s;
    return (n==1 && (p[0]==10 || p[0]==13 || p[0]==11 || p[0]==12)) ||
           (n==2 && ((p[0]==13 && p[1]==10) || (p[0]==0xc2 && p[1]==0x85))) ||
           (n==3 && p[0]==0xe2 && p[1]==0x80 && (p[2]==0xa8 || p[2]==0xa9));
}
static amdt_status probe(builder *b,uint32_t paragraph,uint32_t start,uint32_t end,
                         amdt_bidi_shaped_line **out)
{
    amdt_bidi_wrap_stats *stats=&b->w->stats;
    amdt_status status;
    *out=NULL;
    if(cancelled(b)) return AMDT_CANCELLED;
    if(stats->probes==b->opt.max_probes || end-start>b->opt.max_probe_bytes-stats->probe_bytes)
        return AMDT_LIMIT;
    stats->probes++; stats->probe_bytes+=end-start;
    status=amdt_bidi_shape_line_cached(b->a,paragraph,start,end-start,b->fonts,b->faces,out);
    if(status==AMDT_OK && cancelled(b)) {
        amdt_bidi_shaped_line_free(*out); *out=NULL; return AMDT_CANCELLED;
    }
    return status;
}
static amdt_status empty_metrics(builder *b,uint32_t *ascent,uint32_t *descent)
{
    amdt_style style={0,0};
    uint32_t i;
    for(i=0;i<AMDT_BIDI_SHAPE_FACE_LIMIT;i++) {
        const void *cookie=NULL;
        const amdt_hb_font *font=b->fonts->select(b->fonts->context,style,i,&cookie);
        if(font) return amdt_hb_font_metrics(font,ascent,descent);
    }
    return AMDT_RENDER_ERROR;
}
/* Takes ownership on success only. */
static amdt_status append(builder *b,uint32_t paragraph,uint8_t base,uint32_t start,uint32_t consumed,
                          uint32_t visible,uint32_t flags,amdt_bidi_shaped_line *shape)
{
    amdt_bidi_wrapped *w=b->w;
    amdt_bidi_wrapped_line line={0};
    uint32_t items=amdt_bidi_shaped_count(shape),glyphs=0,missing=0,i;
    uint64_t y,height;
    amdt_status status;
    if(cancelled(b)) return AMDT_CANCELLED;
    if(w->count==b->opt.max_lines || items>b->opt.max_items-w->stats.items) return AMDT_LIMIT;
    for(i=0;i<items;i++) {
        const amdt_bidi_shaped_item *item=amdt_bidi_shaped_get(shape,i);
        uint32_t count=item->run->count;
        if(item->substitute==AMDT_SHAPED_MISSING) missing+=count;
        if(count>b->opt.max_glyphs-w->stats.glyphs-glyphs) return AMDT_LIMIT;
        glyphs+=count;
    }
    line.paragraph=paragraph; line.base_level=base; line.offset=start;
    line.length=consumed-start; line.visible_length=visible-start;
    line.shaped=shape; line.flags=flags;
    if(!shape) {
        status=empty_metrics(b,&line.ascent,&line.descent);
        if(status!=AMDT_OK) return status;
        line.flags|=AMDT_WRAP_EMPTY;
    } else {
        line.width=amdt_bidi_shaped_width(shape);
        line.ascent=amdt_bidi_shaped_ascent(shape);
        line.descent=amdt_bidi_shaped_descent(shape);
        if(line.width>b->opt.width) line.flags|=AMDT_WRAP_OVERFLOW;
    }
    y=(uint64_t)w->height+(w->count?b->opt.line_gap:0);
    height=y+line.ascent+line.descent;
    if(height>UINT32_MAX || height==y) return AMDT_LIMIT;
    line.y=(uint32_t)y;
    status=amdt_grow(&w->lines,&w->capacity,w->count,b->opt.max_lines,sizeof(*w->lines));
    if(status!=AMDT_OK) return status;
    w->lines[w->count++]=line;
    w->height=(uint32_t)height;
    if(line.width>w->width) w->width=line.width;
    w->stats.items+=items; w->stats.glyphs+=glyphs; w->stats.missing+=missing;
    return AMDT_OK;
}
/* Advance of [at,end) by the characters alone, UINT32_MAX when one of them has
 * no known advance. *run is the display run of the last call, or 0. */
static uint32_t estimate(const builder *b,uint32_t *run,uint32_t at,uint32_t end)
{
    const unsigned char *s=(const unsigned char *)b->text.data;
    uint32_t sum=0;
    while(at<end) {
        const amdt_display_run *r=amdt_display_get_run(b->w->display,*run);
        const uint16_t *advances;
        const void *cookie;
        uint32_t stop;
        while(r && r->offset+r->length<=at) r=amdt_display_get_run(b->w->display,++*run);
        if(!r) return UINT32_MAX;
        stop=r->offset+r->length<end?r->offset+r->length:end;
        advances=amdt_hb_font_advances(b->fonts->select(b->fonts->context,r->style,0,&cookie));
        if(!advances) return UINT32_MAX;
        while(at<stop) {
            uint32_t c=s[at]<0x80?s[at]:s[at]<0xc6?(uint32_t)(s[at]&31u)<<6|(s[at+1]&63u):AMDT_HB_ADVANCES;
            if(c>=AMDT_HB_ADVANCES || !advances[c] || advances[c]>INT32_MAX-sum) return UINT32_MAX;
            sum+=advances[c]; at+=c<0x80?1u:2u;
        }
    }
    return sum;
}
static uint32_t run_at(const amdt_display *d,uint32_t pos)
{
    uint32_t lo=0,hi=amdt_display_run_count(d);
    while(lo<hi) {
        uint32_t mid=lo+(hi-lo)/2;
        const amdt_display_run *r=amdt_display_get_run(d,mid);
        if(r->offset+r->length<=pos) lo=mid+1; else hi=mid;
    }
    return lo;
}
static uint32_t next_break(const builder *b,uint32_t at,uint32_t end)
{
    do { ++at; } while(at<end && !(b->policy[at]&ALLOW));
    return at;
}
/* The break where the advances of the characters fill the line, or 0. */
static uint32_t likely_break(const builder *b,uint32_t start,uint32_t end)
{
    uint32_t at=start,sum=0,run=run_at(b->w->display,start);
    while(at<end) {
        uint32_t next=next_break(b,at,end),seen=next,part,space=0;
        if(next<end && next>start+1 && (b->policy[next]&TRIM)) --seen;
        part=estimate(b,&run,at,seen);
        if(part==UINT32_MAX) return 0;
        if((uint64_t)sum+part>b->opt.width) return at;
        if(seen<next && (space=estimate(b,&run,seen,next))==UINT32_MAX) return 0;
        sum+=part+space; at=next;
    }
    return end;
}
/* Whether the line surely overflows with the text up to the next break. The
 * margin is far more than kerning and ligatures take from a word. */
static int overflows(const builder *b,uint32_t width,uint32_t visible,uint32_t next,uint32_t end)
{
    uint32_t run=run_at(b->w->display,visible),more;
    if(next<end && (b->policy[next]&TRIM)) --next;
    more=estimate(b,&run,visible,next);
    return more!=UINT32_MAX && (uint64_t)width+more>(uint64_t)b->opt.width+4u*64u+more/4u;
}
/* Fit one physical span between mandatory separators. The line is the longest
 * legal candidate that fits, or the first one when none does. Each probe
 * shapes the candidate exactly; its measured width only chooses the next one,
 * between the longest known fit (lo) and the shortest known overflow (hi).
 * Advances of characters choose the first candidate and may spare the proof
 * that the next one overflows; they never accept a line.
 * Shape ownership is transferred only at append. */
static amdt_status fit(builder *b,uint32_t paragraph,uint8_t base,uint32_t start,uint32_t end,
                       uint32_t separator_end,uint32_t final_flags)
{
    if(start==end) {
        if(separator_end==end) return AMDT_OK;
        return append(b,paragraph,base,start,separator_end,end,final_flags,NULL);
    }
    while(start<end) {
        uint32_t lo=start,hi=0,best_visible=start,tries=0,likely=likely_break(b,start,end);
        uint64_t target=likely?likely:(uint64_t)start+b->guess;
        amdt_bidi_shaped_line *best=NULL;
        amdt_status status;
        if(cancelled(b)) return AMDT_CANCELLED;
        if(b->w->count==b->opt.max_lines) return AMDT_LIMIT;
        while(lo<end) {
            uint32_t first=next_break(b,lo,end),at,visible,width;
            amdt_bidi_shaped_line *candidate=NULL;
            if(hi && first>=hi) break;
            if(target>(hi?hi-1:end)) target=hi?hi-1:end;
            at=target<first?first:(uint32_t)target;
            while(at>first && at<end && !(b->policy[at]&ALLOW)) --at;
            visible=at;
            if(at<end && at>start+1 && (b->policy[at]&TRIM)) --visible;
            status=probe(b,paragraph,start,visible,&candidate);
            if(status!=AMDT_OK) { amdt_bidi_shaped_line_free(best); return status; }
            width=amdt_bidi_shaped_width(candidate);
            if(width<=b->opt.width || (!best && at==first)) {
                amdt_bidi_shaped_line_free(best);
                best=candidate; best_visible=visible; lo=at;
                if(width>b->opt.width) break; /* first indivisible unit */
                if(lo<end && overflows(b,width,visible,next_break(b,lo,end),end)) break;
            } else { amdt_bidi_shaped_line_free(candidate); hi=at; }
            /* By proportion; by halves if that does not converge. */
            if(++tries>6u && hi) target=lo+(hi-lo)/2u;
            else target=width?start+(uint64_t)(at-start)*b->opt.width/width:end;
        }
        status=append(b,paragraph,base,start,lo==end?separator_end:lo,best_visible,
                      lo==end?final_flags:AMDT_WRAP_SOFT,best);
        if(status!=AMDT_OK) { amdt_bidi_shaped_line_free(best); return status; }
        if(lo<end) b->guess=lo-start;
        start=lo;
    }
    return AMDT_OK;
}
static amdt_status wrap_paragraph(builder *b,uint32_t index,const amdt_bidi_paragraph *p)
{
    uint32_t start=p->offset,pos=start,pend=start+p->length-p->separator_bytes;
    uint32_t paragraph_end=start+p->length;
    amdt_status status;
    /* U+2028 and other line separators can be inside one UAX #9
     * paragraph. They end a physical line without changing base level. */
    while(pos<pend) {
        uint32_t egc=pos;
        do { ++pos; } while(pos<pend && !(b->flags[pos-1]&AMDT_U_GRAPHEME));
        if(!(pos&1023u) && cancelled(b)) return AMDT_CANCELLED;
        if(mandatory(b->text.data+egc,pos-egc)) {
            uint32_t flags=AMDT_WRAP_HARD;
            if(!(b->flags[pos-1]&AMDT_U_HARD)) return AMDT_RENDER_ERROR;
            if(pos==paragraph_end) flags|=AMDT_WRAP_PARAGRAPH_END;
            status=fit(b,index,p->base_level,start,egc,pos,flags);
            if(status!=AMDT_OK) return status;
            start=pos;
        } else if(pos<pend && (b->flags[pos-1]&AMDT_U_HARD)) return AMDT_RENDER_ERROR;
    }
    if(start<pend || paragraph_end>pend)
        return fit(b,index,p->base_level,start,pend,paragraph_end,
                   AMDT_WRAP_PARAGRAPH_END|(p->separator_bytes?AMDT_WRAP_HARD:0));
    return AMDT_OK;
}
amdt_status amdt_bidi_wrap_build(const amdt_bidi_shape_analysis *a,const amdt_bidi_shape_fonts *fonts,
                                const amdt_bidi_wrap_options *opt,amdt_bidi_wrapped **out)
{
    builder b={0};
    const amdt_bidi *resolved;
    const amdt_display *d;
    size_t n;
    uint32_t i;
    amdt_status status;
    if(!out) return AMDT_INVALID_ARGUMENT;
    *out=NULL;
    if(!a || !fonts || !fonts->select) return AMDT_INVALID_ARGUMENT;
    amdt_bidi_wrap_options_init(&b.opt);
    if(opt) b.opt=*opt;
    if(b.opt.alignment<AMDT_ALIGN_DEFAULT || b.opt.alignment>AMDT_ALIGN_RIGHT ||
       !b.opt.width || !b.opt.max_lines || !b.opt.max_probes || !b.opt.max_probe_bytes ||
       !b.opt.max_items || !b.opt.max_glyphs) return AMDT_INVALID_ARGUMENT;
    b.a=a; b.fonts=fonts;
    b.guess=b.opt.width/(7u*64u)+1u; /* pixels of an average letter */
    if(cancelled(&b)) return AMDT_CANCELLED;
    resolved=amdt_bidi_shape_resolved(a); d=amdt_bidi_shape_display(a);
    b.text=amdt_display_text(d); b.flags=amdt_bidi_shape_boundaries(a,&n);
    if(n!=b.text.length) return AMDT_RENDER_ERROR;
    b.w=calloc(1,sizeof(*b.w));
    if(!b.w) return AMDT_OUT_OF_MEMORY;
    b.w->fit_width=b.opt.width; b.w->display=d; b.w->alignment=b.opt.alignment;
    if(n) b.faces=calloc(n,1);
    status=n && !b.faces?AMDT_OUT_OF_MEMORY:policy_build(&b,d);
    if(status!=AMDT_OK) goto fail;
    for(i=0;i<amdt_bidi_paragraph_count(resolved);i++) {
        status=wrap_paragraph(&b,i,amdt_bidi_get_paragraph(resolved,i));
        if(status!=AMDT_OK) goto fail;
    }
    if(cancelled(&b)) { status=AMDT_CANCELLED; goto fail; }
    free(b.policy); free(b.faces); *out=b.w; return AMDT_OK;
fail:
    free(b.policy); free(b.faces); amdt_bidi_wrap_free(b.w); return status;
}
