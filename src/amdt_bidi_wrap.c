#include "amdt_bidi_wrap.h"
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
} builder;
enum { ALLOW=1u, TRIM=2u };

void amdt_bidi_wrap_options_init(amdt_bidi_wrap_options *o)
{
    if(!o) return;
    memset(o,0,sizeof(*o)); o->width=640u*64u; o->line_gap=4u*64u;
    o->max_lines=AMDT_BIDI_WRAP_LINE_LIMIT; o->max_probes=AMDT_BIDI_WRAP_PROBE_LIMIT;
    o->max_probe_bytes=AMDT_BIDI_WRAP_BYTE_BUDGET;
    o->max_items=AMDT_BIDI_WRAP_ITEM_LIMIT; o->max_glyphs=AMDT_BIDI_WRAP_GLYPH_LIMIT;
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
    status=amdt_bidi_shape_line(b->a,paragraph,start,end-start,b->fonts,out);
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
    uint32_t items=amdt_bidi_shaped_count(shape),glyphs=0,i;
    uint64_t y,height;
    amdt_status status;
    if(cancelled(b)) return AMDT_CANCELLED;
    if(w->count==b->opt.max_lines || items>b->opt.max_items-w->stats.items) return AMDT_LIMIT;
    for(i=0;i<items;i++) {
        uint32_t count=amdt_bidi_shaped_get(shape,i)->run->count;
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
    if(w->count==w->capacity) {
        uint32_t cap=w->capacity?w->capacity*2u:16u;
        amdt_bidi_wrapped_line *lines;
        if(cap>b->opt.max_lines) cap=b->opt.max_lines;
        lines=realloc(w->lines,(size_t)cap*sizeof(*lines));
        if(!lines) return AMDT_OUT_OF_MEMORY;
        w->lines=lines; w->capacity=cap;
    }
    w->lines[w->count++]=line;
    w->height=(uint32_t)height;
    if(line.width>w->width) w->width=line.width;
    w->stats.items+=items; w->stats.glyphs+=glyphs;
    return AMDT_OK;
}
/* Fit one physical span between mandatory separators. No width
 * monotonicity assumption: try consecutive candidates until first
 * measured overflow. Shape ownership transferred only at append. */
static amdt_status fit(builder *b,uint32_t paragraph,uint8_t base,uint32_t start,uint32_t end,
                       uint32_t separator_end,uint32_t final_flags)
{
    if(start==end) {
        if(separator_end==end) return AMDT_OK;
        return append(b,paragraph,base,start,separator_end,end,final_flags,NULL);
    }
    while(start<end) {
        uint32_t cursor=start,best_end=0,best_visible=0;
        amdt_bidi_shaped_line *best=NULL;
        amdt_status status;
        if(cancelled(b)) return AMDT_CANCELLED;
        if(b->w->count==b->opt.max_lines) return AMDT_LIMIT;
        do {
            uint32_t visible;
            amdt_bidi_shaped_line *candidate=NULL;
            do {
                ++cursor;
                if(!(cursor&1023u) && cancelled(b)) {
                    amdt_bidi_shaped_line_free(best); return AMDT_CANCELLED;
                }
            } while(cursor<end && !(b->policy[cursor]&ALLOW));
            visible=cursor;
            if(cursor<end && cursor>start+1 && (b->policy[cursor]&TRIM)) --visible;
            status=probe(b,paragraph,start,visible,&candidate);
            if(status!=AMDT_OK) { amdt_bidi_shaped_line_free(best); return status; }
            if(amdt_bidi_shaped_width(candidate)>b->opt.width && best) {
                amdt_bidi_shaped_line_free(candidate); break;
            }
            amdt_bidi_shaped_line_free(best);
            best=candidate; best_end=cursor; best_visible=visible;
            if(amdt_bidi_shaped_width(best)>b->opt.width) break; /* first indivisible unit */
        } while(cursor<end);
        status=append(b,paragraph,base,start,best_end==end?separator_end:best_end,best_visible,
                      best_end==end?final_flags:AMDT_WRAP_SOFT,best);
        if(status!=AMDT_OK) { amdt_bidi_shaped_line_free(best); return status; }
        start=best_end;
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
    if(b.opt.max_lines>AMDT_BIDI_WRAP_LINE_LIMIT || b.opt.max_probes>AMDT_BIDI_WRAP_PROBE_LIMIT ||
       b.opt.max_probe_bytes>AMDT_BIDI_WRAP_BYTE_BUDGET || b.opt.max_items>AMDT_BIDI_WRAP_ITEM_LIMIT ||
       b.opt.max_glyphs>AMDT_BIDI_WRAP_GLYPH_LIMIT) return AMDT_LIMIT;
    b.a=a; b.fonts=fonts;
    if(cancelled(&b)) return AMDT_CANCELLED;
    resolved=amdt_bidi_shape_resolved(a); d=amdt_bidi_shape_display(a);
    b.text=amdt_display_text(d); b.flags=amdt_bidi_shape_boundaries(a,&n);
    if(n!=b.text.length) return AMDT_RENDER_ERROR;
    b.w=calloc(1,sizeof(*b.w));
    if(!b.w) return AMDT_OUT_OF_MEMORY;
    b.w->fit_width=b.opt.width; b.w->display=d; b.w->alignment=b.opt.alignment;
    status=policy_build(&b,d);
    if(status!=AMDT_OK) goto fail;
    for(i=0;i<amdt_bidi_paragraph_count(resolved);i++) {
        status=wrap_paragraph(&b,i,amdt_bidi_get_paragraph(resolved,i));
        if(status!=AMDT_OK) goto fail;
    }
    if(cancelled(&b)) { status=AMDT_CANCELLED; goto fail; }
    free(b.policy); *out=b.w; return AMDT_OK;
fail:
    free(b.policy); amdt_bidi_wrap_free(b.w); return status;
}
