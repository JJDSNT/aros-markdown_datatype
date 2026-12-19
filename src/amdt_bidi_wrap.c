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
    uint32_t moved;
    int unshaped;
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
    int plain;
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

int amdt_bidi_wrap_shaped(const amdt_bidi_wrapped *w) { return w && !w->unshaped; }
uint32_t amdt_bidi_wrap_moved(const amdt_bidi_wrapped *w) { return w?w->moved:0; }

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
typedef struct { uint32_t at,visible,width,ascent,descent,glyphs,items,moved; } measured_line;
/* Takes ownership on success only. Without a shape the line is the measured
 * one, or else empty. */
static amdt_status append(builder *b,uint32_t paragraph,uint8_t base,uint32_t start,uint32_t consumed,
                          uint32_t visible,uint32_t flags,amdt_bidi_shaped_line *shape,
                          const measured_line *measured)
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
    if(!shape && measured) {
        items=measured->items; glyphs=measured->glyphs;
        if(items>b->opt.max_items-w->stats.items || glyphs>b->opt.max_glyphs-w->stats.glyphs) return AMDT_LIMIT;
    }
    line.paragraph=paragraph; line.base_level=base; line.offset=start;
    line.length=consumed-start; line.visible_length=visible-start;
    line.shaped=shape; line.flags=flags;
    if(!shape && measured) {
        line.width=measured->width; line.ascent=measured->ascent; line.descent=measured->descent;
        if(line.width>b->opt.width) line.flags|=AMDT_WRAP_OVERFLOW;
    } else if(!shape) {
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
    if(measured) {
        w->stats.measured++;
        if(!shape) w->unshaped=1;
        if(measured->moved>w->moved) w->moved=measured->moved;
    }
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
/* Words measured once. Text is cut at spaces and where the style changes, and
 * each word is shaped between two spaces. When HarfBuzz reports that breaking
 * before and after the word is safe, the line has exactly the sum of their
 * advances. Any doubt leaves the line to the exact search below. */
#define WORD_BYTES 22u
typedef struct {
    const amdt_hb_font *font; /* NULL: free */
    uint32_t hash,advance;
    uint16_t moved;
    uint8_t length,glyphs; /* glyphs 0: cannot be added up */
    char text[WORD_BYTES+2u];
} word;
struct amdt_bidi_words { uint32_t mask; word table[1]; };
amdt_bidi_words *amdt_bidi_words_create(uint32_t text_bytes)
{
    uint32_t count=64u;
    amdt_bidi_words *w;
    while(count<2048u && count<text_bytes/32u) count*=2u;
    w=calloc(1,sizeof(*w)+(count-1u)*sizeof(word));
    if(w) w->mask=count-1u;
    return w;
}
void amdt_bidi_words_free(amdt_bidi_words *w) { free(w); }

/* One character of the profile: Latin letters and the common signs of the
 * text around them, each a grapheme. 0 when it is another one. */
static uint32_t latin(const unsigned char *s,int *letter)
{
    uint32_t c=s[0];
    if(c<0x80) {
        if((c|32u)>='a' && (c|32u)<='z') *letter=1;
        return c>=0x20 && c<0x7f;
    }
    if(c<0xc6) {
        c=(c&31u)<<6|(s[1]&63u);
        if(c<0xa0 || c>=0x180 || c==0xad) return 0;
        if(c>=0xc0 && c!=0xd7 && c!=0xf7) *letter=1;
        return 2;
    }
    if(c==0xe2 && (s[1]==0x80 || s[1]==0x81)) {
        c=0x2000u|(s[1]&1u)<<6|(s[2]&63u);
        return (c>=0x2010 && c<0x2028) || (c>=0x2030 && c<0x205f)?3:0;
    }
    return 0;
}
static int measure_word(const amdt_hb_font *font,uint32_t space,const char *s,uint32_t n,word *out)
{
    char local[WORD_BYTES+2u],*text=n<=WORD_BYTES?local:malloc((size_t)n+2u);
    amdt_hb_run *run=NULL;
    uint32_t i,advance=0,moved=0;
    int ok=0;
    if(!text) return 0;
    text[0]=text[n+1u]=' '; memcpy(text+1,s,n);
    out->glyphs=0;
    if(amdt_hb_shape_range(font,text,(size_t)n+2u,0,n+2u,AMDT_HB_LTR,0x4c61746eu,&run)!=AMDT_OK) goto done;
    ok=1;
    if(run->missing || run->count<3u || run->count-2u>UINT8_MAX || run->glyphs[0].cluster!=0 ||
       run->glyphs[1].cluster!=1u || run->glyphs[run->count-1u].cluster!=n+1u ||
       (run->glyphs[1].flags&AMDT_HB_UNSAFE_BREAK) || (run->glyphs[run->count-1u].flags&AMDT_HB_UNSAFE_BREAK) ||
       run->glyphs[0].x_advance!=(int32_t)space || run->glyphs[run->count-1u].x_advance!=(int32_t)space) goto done;
    for(i=1;i+1u<run->count;i++) {
        const amdt_hb_glyph *g=&run->glyphs[i];
        int64_t dx=g->x_offset,dy=g->y_offset;
        if(g->x_advance<0 || g->y_advance || (uint32_t)g->x_advance>INT32_MAX-advance) goto done;
        advance+=(uint32_t)g->x_advance;
        if(dx<0) dx=-dx;
        if(dy<0) dy=-dy;
        if(dy>dx) dx=dy;
        if(dx/64>moved) moved=(uint32_t)(dx/64);
    }
    if(moved>UINT16_MAX) goto done;
    out->advance=advance; out->moved=(uint16_t)moved; out->glyphs=(uint8_t)(run->count-2u);
done:
    amdt_hb_run_free(run);
    if(text!=local) free(text);
    return ok;
}
static const word *find_word(amdt_bidi_words *c,const amdt_hb_font *font,uint32_t space,
                             const char *s,uint32_t n,word *scratch)
{
    uint32_t h=2166136261u,i;
    word *w;
    for(i=0;i<n;i++) h=(h^(unsigned char)s[i])*16777619u;
    h^=h>>15;
    w=&c->table[(h^(uint32_t)((uintptr_t)font>>4))&c->mask&~1u];
    for(i=0;i<2u;i++) { /* two places for each word; the second is the older one */
        const word *t=&w[i];
        if(t->font!=font || t->hash!=h || t->length!=n || memcmp(t->text,s,n)) continue;
        if(i) { word swap=w[0]; w[0]=w[1]; w[1]=swap; }
        return w;
    }
    if(n<=WORD_BYTES) w[1]=w[0];
    if(n>WORD_BYTES) w=scratch;
    w->font=NULL;
    if(!measure_word(font,space,s,n,w)) return NULL;
    if(n<=WORD_BYTES) { memcpy(w->text,s,n); w->length=(uint8_t)n; w->hash=h; w->font=font; }
    return w;
}
/* Width of the text from the start of a line to pos. A word that is not over
 * at pos is in `open`, measured from `token`. */
typedef struct {
    uint32_t pos,token,item_end,run;
    uint64_t closed;
    uint32_t space;
    const amdt_hb_font *font;
    measured_line line; /* metrics; width is closed + open */
    uint32_t open,open_glyphs,open_moved;
    int letters;
} cursor;
static int measure_open(builder *b,cursor *c)
{
    word scratch;
    const word *w;
    c->open=c->open_glyphs=0;
    if(c->token==c->pos) return 1;
    w=find_word(b->opt.words,c->font,c->space,b->text.data+c->token,c->pos-c->token,&scratch);
    if(!w || !w->glyphs) return 0;
    c->open=w->advance; c->open_glyphs=w->glyphs;
    if(w->moved>c->line.moved) c->line.moved=w->moved;
    return 1;
}
static int same_look(const amdt_display_run *a,const amdt_display_run *b)
{
    return a->style.flags==b->style.flags && a->style.heading_level==b->style.heading_level &&
           a->link==b->link && a->image==b->image;
}
/* The next display run goes on with the item. One run at a time: looking for
 * the end of the item would go through the whole paragraph at every line. */
static int same_item_goes_on(const builder *b,cursor *c)
{
    const amdt_display *d=b->w->display;
    const amdt_display_run *r=amdt_display_get_run(d,c->run),*next;
    uint32_t i=c->run+1u;
    if(!c->font) return 0; /* no item yet */
    while((next=amdt_display_get_run(d,i)) && !next->length) i++;
    if(!next || next->offset!=c->item_end || !same_look(r,next)) return 0;
    c->run=i; c->item_end=next->offset+next->length; return 1;
}
static int next_item(builder *b,cursor *c)
{
    const amdt_display *d=b->w->display;
    const amdt_display_run *r=amdt_display_get_run(d,c->run);
    const void *cookie;
    const uint16_t *advances;
    uint32_t ascent,descent;
    while(r && r->offset+r->length<=c->pos) r=amdt_display_get_run(d,++c->run);
    if(!r || r->offset>c->pos) return 0;
    c->item_end=r->offset+r->length;
    c->font=b->fonts->select(b->fonts->context,r->style,0,&cookie);
    advances=amdt_hb_font_advances(c->font);
    if(!advances || !advances[' '] || amdt_hb_font_metrics(c->font,&ascent,&descent)!=AMDT_OK) return 0;
    c->space=advances[' '];
    if(ascent>c->line.ascent) c->line.ascent=ascent;
    if(descent>c->line.descent) c->line.descent=descent;
    c->line.items++;
    return 1;
}
static int extend(builder *b,cursor *c,uint32_t to)
{
    const unsigned char *s=(const unsigned char *)b->text.data;
    int moved=0;
    while(c->pos<to) {
        if(c->pos==c->item_end) (void)same_item_goes_on(b,c);
        if(c->pos==c->item_end || s[c->pos]==' ') {
            if(moved && !measure_open(b,c)) return 0;
            moved=0; c->closed+=c->open; c->line.glyphs+=c->open_glyphs;
            c->open=c->open_glyphs=0; c->token=c->pos;
            if(c->pos==c->item_end && !next_item(b,c)) return 0;
            if(s[c->pos]==' ') {
                c->closed+=c->space; c->line.glyphs++; c->token=++c->pos;
                continue;
            }
        }
        while(c->pos<to && c->pos<c->item_end && s[c->pos]!=' ') {
            uint32_t n=latin(s+c->pos,&c->letters);
            if(!n) return 0;
            c->pos+=n;
        }
        moved=1;
    }
    if(moved && !measure_open(b,c)) return 0;
    return c->closed+c->open<=INT32_MAX;
}
/* The line the exact search would find, 0 when that is not certain. */
static int measure_line(builder *b,uint32_t start,uint32_t end,measured_line *out)
{
    cursor c;
    uint32_t at=start;
    int letters=0,found=0;
    memset(&c,0,sizeof(c));
    c.pos=c.token=c.item_end=start; c.run=run_at(b->w->display,start);
    while(at<end) {
        uint32_t visible;
        at=next_break(b,at,end); visible=at;
        if(at<end && at>start+1 && (b->policy[at]&TRIM)) --visible;
        if(!extend(b,&c,visible)) return 0;
        if(c.closed+c.open>b->opt.width && found) break;
        *out=c.line; out->at=at; out->visible=visible; out->width=(uint32_t)(c.closed+c.open);
        out->glyphs+=c.open_glyphs; letters=c.letters; found=1;
        if(out->width>b->opt.width) break;
        if(!extend(b,&c,at)) return 0;
    }
    return found && letters; /* digits and signs alone are not Latin script */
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
        return append(b,paragraph,base,start,separator_end,end,final_flags,NULL,NULL);
    }
    while(start<end) {
        uint32_t lo=start,hi=0,best_visible=start,tries=0,likely;
        uint64_t target;
        amdt_bidi_shaped_line *best=NULL;
        measured_line line;
        amdt_status status;
        if(cancelled(b)) return AMDT_CANCELLED;
        if(b->w->count==b->opt.max_lines) return AMDT_LIMIT;
        if(b->plain && b->opt.words && measure_line(b,start,end,&line)) {
            if(!b->opt.measure) {
                status=probe(b,paragraph,start,line.visible,&best);
                if(status!=AMDT_OK) return status;
            }
            status=append(b,paragraph,base,start,line.at==end?separator_end:line.at,line.visible,
                          line.at==end?final_flags:AMDT_WRAP_SOFT,best,&line);
            if(status!=AMDT_OK) { amdt_bidi_shaped_line_free(best); return status; }
            start=line.at;
            continue;
        }
        likely=likely_break(b,start,end);
        target=likely?likely:(uint64_t)start+b->guess;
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
                      lo==end?final_flags:AMDT_WRAP_SOFT,best,NULL);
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
    b.plain=amdt_bidi_plain(resolved);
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
