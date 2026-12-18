#include "amdt_bidi_shape.h"
#include <hb.h>
#include <stdlib.h>

struct amdt_bidi_shape_analysis {
    const amdt_display *display;
    amdt_display_unicode *unicode;
    amdt_bidi *bidi;
    unsigned char *format_paragraphs;
};
struct amdt_bidi_shaped_line {
    amdt_bidi_shaped_item *items;
    uint32_t count,width,ascent,descent;
};

void amdt_bidi_shape_analysis_free(amdt_bidi_shape_analysis *a)
{
    if(a) { amdt_display_unicode_free(a->unicode); amdt_bidi_free(a->bidi); free(a->format_paragraphs); free(a); }
}
static uint32_t scalar(const char *s,uint32_t *i);

amdt_status amdt_bidi_shape_analyze(const amdt_display *d,amdt_bidi_direction dir,
                                    amdt_bidi_shape_analysis **out)
{
    amdt_bidi_shape_analysis *a;
    amdt_status status;
    if(!out) return AMDT_INVALID_ARGUMENT;
    *out=NULL;
    if(!d) return AMDT_INVALID_ARGUMENT;
    a=calloc(1,sizeof(*a));
    if(!a) return AMDT_OUT_OF_MEMORY;
    a->display=d;
    status=amdt_display_unicode_build(d,&a->unicode);
    if(status==AMDT_OK) status=amdt_bidi_build_display(d,dir,&a->bidi);
    if(status!=AMDT_OK) { amdt_bidi_shape_analysis_free(a); return status; }
    {
        uint32_t count=amdt_bidi_paragraph_count(a->bidi),i;
        if(count) {
            amdt_view text=amdt_display_text(d);
            hb_unicode_funcs_t *u=hb_unicode_funcs_get_default();
            a->format_paragraphs=calloc(count,1);
            if(!a->format_paragraphs) { amdt_bidi_shape_analysis_free(a); return AMDT_OUT_OF_MEMORY; }
            /* Detect format controls once; their effects can cross line
             * boundaries. Keep the resolved provider usable independently. */
            for(i=0;i<count;i++) {
                const amdt_bidi_paragraph *p=amdt_bidi_get_paragraph(a->bidi,i);
                uint32_t pos=p->offset,end=pos+p->length-p->separator_bytes;
                while(pos<end) {
                    uint32_t cp=scalar(text.data,&pos);
                    if(hb_unicode_general_category(u,cp)==HB_UNICODE_GENERAL_CATEGORY_FORMAT)
                        a->format_paragraphs[i]=1;
                }
            }
        }
    }
    *out=a; return AMDT_OK;
}
const amdt_bidi *amdt_bidi_shape_resolved(const amdt_bidi_shape_analysis *a) { return a?a->bidi:NULL; }
const amdt_display *amdt_bidi_shape_display(const amdt_bidi_shape_analysis *a) { return a?a->display:NULL; }
const unsigned char *amdt_bidi_shape_boundaries(const amdt_bidi_shape_analysis *a,size_t *length)
{ return amdt_display_unicode_flags(a?a->unicode:NULL,length); }

void amdt_bidi_shaped_line_free(amdt_bidi_shaped_line *l)
{
    if(l) {
        uint32_t i;
        for(i=0;i<l->count;i++) amdt_hb_run_free((amdt_hb_run *)l->items[i].run);
        free(l->items); free(l);
    }
}
uint32_t amdt_bidi_shaped_count(const amdt_bidi_shaped_line *l) { return l?l->count:0; }
const amdt_bidi_shaped_item *amdt_bidi_shaped_get(const amdt_bidi_shaped_line *l,uint32_t i)
{ return l && i<l->count?&l->items[i]:NULL; }
uint32_t amdt_bidi_shaped_width(const amdt_bidi_shaped_line *l) { return l?l->width:0; }
uint32_t amdt_bidi_shaped_ascent(const amdt_bidi_shaped_line *l) { return l?l->ascent:0; }
uint32_t amdt_bidi_shaped_descent(const amdt_bidi_shaped_line *l) { return l?l->descent:0; }

static int boundary(const unsigned char *flags,uint32_t p)
{ return !p || (flags[p-1]&AMDT_U_GRAPHEME); }

static uint32_t scalar(const char *s,uint32_t *i)
{
    const unsigned char *p=(const unsigned char *)s+*i;
    uint32_t cp=p[0];
    unsigned len=1,j;
    if(cp>=0xc0 && cp<0xe0) { len=2; cp&=31u; }
    else if(cp>=0xe0 && cp<0xf0) { len=3; cp&=15u; }
    else if(cp>=0xf0) { len=4; cp&=7u; }
    for(j=1;j<len;j++) cp=(cp<<6)|(p[j]&63u);
    *i+=len; return cp;
}
static int supported(hb_script_t script)
{
    return script==HB_SCRIPT_LATIN || script==HB_SCRIPT_HEBREW || script==HB_SCRIPT_ARABIC ||
           script==HB_SCRIPT_GREEK || script==HB_SCRIPT_CYRILLIC || script==HB_SCRIPT_DEVANAGARI ||
           script==HB_SCRIPT_HAN || script==HB_SCRIPT_HIRAGANA || script==HB_SCRIPT_KATAKANA;
}
/* Scan exactly one EGC. Ambiguous cross-script clusters and directional
 * controls intentionally fail the initial rendering profile. */
static amdt_status egc_script(const char *s,const unsigned char *flags,uint32_t end,
                              uint32_t *pos,hb_script_t *out)
{
    hb_unicode_funcs_t *u=hb_unicode_funcs_get_default();
    hb_script_t script=HB_SCRIPT_COMMON;
    do {
        uint32_t cp=scalar(s,pos);
        hb_script_t sc=hb_unicode_script(u,cp);
        hb_unicode_general_category_t cat=hb_unicode_general_category(u,cp);
        if(cat==HB_UNICODE_GENERAL_CATEGORY_CONTROL || cat==HB_UNICODE_GENERAL_CATEGORY_FORMAT ||
           cat==HB_UNICODE_GENERAL_CATEGORY_LINE_SEPARATOR ||
           cat==HB_UNICODE_GENERAL_CATEGORY_PARAGRAPH_SEPARATOR)
            return AMDT_RENDER_ERROR;
        if(sc!=HB_SCRIPT_COMMON && sc!=HB_SCRIPT_INHERITED) {
            if(!supported(sc) || (script!=HB_SCRIPT_COMMON && script!=sc)) return AMDT_RENDER_ERROR;
            script=sc;
        }
    } while(*pos<end && !boundary(flags,*pos));
    *out=script; return AMDT_OK;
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
static amdt_status metadata(const amdt_display *d,uint32_t start,uint32_t end,amdt_bidi_shaped_item *item)
{
    uint32_t i=run_at(d,start);
    const amdt_display_run *r=amdt_display_get_run(d,i);
    if(!r || r->offset>start) return AMDT_RENDER_ERROR;
    item->style=r->style; item->link=r->link; item->image=r->image;
    while(r->offset+r->length<end) {
        r=amdt_display_get_run(d,++i);
        if(!r) return AMDT_RENDER_ERROR;
        if(r->link!=item->link) item->link=AMDT_NONE;
        if(r->image!=item->image) item->image=AMDT_NONE;
    }
    if(item->link==AMDT_NONE) item->style.flags&=~AMDT_STYLE_LINK;
    if(item->image==AMDT_NONE) item->style.flags&=~AMDT_STYLE_IMAGE_ALT;
    return AMDT_OK;
}
static int same_item(const amdt_bidi_shaped_item *a,const amdt_bidi_shaped_item *b)
{
    return a->script_tag==b->script_tag && a->style.flags==b->style.flags &&
           a->style.heading_level==b->style.heading_level && a->link==b->link && a->image==b->image;
}
static amdt_status shape_item(amdt_bidi_shaped_line *l,amdt_bidi_shaped_item *item,
                              const amdt_bidi_run *b,const char *s,const unsigned char *flags,
                              const amdt_bidi_shape_fonts *fonts,uint32_t *glyphs)
{
    unsigned k;
    amdt_hb_run *run=NULL;
    amdt_status status;
    for(k=0;k<AMDT_BIDI_SHAPE_FACE_LIMIT;k++) {
        const void *cookie=NULL;
        const amdt_hb_font *f=fonts->select(fonts->context,item->style,k,&cookie);
        if(!f) continue;
        status=amdt_hb_shape_range(f,s+b->offset,b->length,item->offset-b->offset,
                                   item->length,b->level&1?AMDT_HB_RTL:AMDT_HB_LTR,
                                   item->script_tag,&run);
        if(status!=AMDT_OK) return status;
        if(run->missing) { amdt_hb_run_free(run); run=NULL; continue; }
        item->face_cookie=cookie; item->run=run; break;
    }
    if(!run) return AMDT_RENDER_ERROR;
    if(!run->count) return AMDT_RENDER_ERROR;
    if(run->count>AMDT_BIDI_SHAPE_GLYPH_LIMIT-*glyphs ||
       run->x_advance<0 || run->x_advance>UINT32_MAX-l->width) return AMDT_LIMIT;
    if(run->glyphs[b->level&1?run->count-1:0].cluster!=0) return AMDT_RENDER_ERROR;
    {
        uint32_t j;
        int64_t advance=0;
        for(j=0;j<run->count;j++) {
            uint32_t offset=item->offset+run->glyphs[j].cluster;
            if(run->glyphs[j].y_advance || !boundary(flags,offset)) return AMDT_RENDER_ERROR;
            advance+=run->glyphs[j].x_advance;
            if(j+1==run->count || run->glyphs[j+1].cluster!=run->glyphs[j].cluster) {
                if(advance<0) return AMDT_RENDER_ERROR;
                advance=0;
            }
        }
    }
    item->x=l->width; l->width+=(uint32_t)run->x_advance;
    if(run->ascent>l->ascent) l->ascent=run->ascent;
    if(run->descent>l->descent) l->descent=run->descent;
    *glyphs+=run->count; return AMDT_OK;
}
amdt_status amdt_bidi_shape_line(const amdt_bidi_shape_analysis *a,uint32_t paragraph,
                                 uint32_t offset,uint32_t length,const amdt_bidi_shape_fonts *fonts,
                                 amdt_bidi_shaped_line **out)
{
    amdt_bidi_shaped_line *l=NULL;
    amdt_bidi_line *line=NULL;
    const amdt_bidi_paragraph *p;
    amdt_view text;
    size_t n;
    const unsigned char *flags;
    uint32_t i,cap,glyphs=0;
    amdt_status status;
    if(!out) return AMDT_INVALID_ARGUMENT;
    *out=NULL;
    if(!a || !fonts || !fonts->select || !length) return AMDT_INVALID_ARGUMENT;
    p=amdt_bidi_get_paragraph(a->bidi,paragraph);
    if(!p || offset<p->offset || offset>p->offset+p->length-p->separator_bytes ||
       length>p->offset+p->length-p->separator_bytes-offset) return AMDT_INVALID_ARGUMENT;
    text=amdt_display_text(a->display);
    flags=amdt_display_unicode_flags(a->unicode,&n);
    if(offset+length>n || !boundary(flags,offset) || !boundary(flags,offset+length))
        return AMDT_INVALID_ARGUMENT;
    if(a->format_paragraphs[paragraph]) return AMDT_RENDER_ERROR;
    status=amdt_bidi_build_line(a->bidi,paragraph,offset,length,&line);
    if(status!=AMDT_OK) return status;
    status=AMDT_OUT_OF_MEMORY;
    l=calloc(1,sizeof(*l));
    if(!l) goto done;
    cap=length<AMDT_BIDI_SHAPE_ITEM_LIMIT?length:AMDT_BIDI_SHAPE_ITEM_LIMIT;
    l->items=calloc(cap,sizeof(*l->items));
    if(!l->items) goto done;
    for(i=0;i<amdt_bidi_run_count(line);i++) {
        const amdt_bidi_run *b=amdt_bidi_get_run(line,i);
        uint32_t end=b->offset+b->length,pos=b->offset,first=l->count,j;
        hb_script_t current=HB_SCRIPT_COMMON,sc;
        if(!boundary(flags,pos) || !boundary(flags,end)) { status=AMDT_RENDER_ERROR; goto done; }
        /* Leading Common/Inherited EGCs take the first explicit script in
         * this directional run. Subsequent ones inherit the previous. */
        while(pos<end && current==HB_SCRIPT_COMMON) {
            status=egc_script(text.data,flags,end,&pos,&current);
            if(status!=AMDT_OK) goto done;
        }
        pos=b->offset;
        while(pos<end) {
            amdt_bidi_shaped_item item={0};
            item.offset=pos; item.level=b->level;
            status=egc_script(text.data,flags,end,&pos,&sc);
            if(status!=AMDT_OK) goto done;
            if(sc!=HB_SCRIPT_COMMON) current=sc;
            item.script_tag=(uint32_t)hb_script_to_iso15924_tag(current);
            item.length=pos-item.offset;
            status=metadata(a->display,item.offset,pos,&item);
            if(status!=AMDT_OK) goto done;
            if(l->count>first && same_item(&l->items[l->count-1],&item))
                l->items[l->count-1].length+=item.length;
            else {
                if(l->count==cap) { status=AMDT_LIMIT; goto done; }
                l->items[l->count++]=item;
            }
        }
        /* Only reorder item descriptors. Each item is shaped in logical
         * order with explicit direction and context, never reverse UTF-8. */
        if(b->level&1) for(j=0;j<(l->count-first)/2;j++) {
            amdt_bidi_shaped_item tmp=l->items[first+j];
            l->items[first+j]=l->items[l->count-1-j];
            l->items[l->count-1-j]=tmp;
        }
        for(j=first;j<l->count;j++) {
            status=shape_item(l,&l->items[j],b,text.data,flags,fonts,&glyphs);
            if(status!=AMDT_OK) goto done;
        }
    }
    *out=l; l=NULL; status=AMDT_OK;
done:
    amdt_bidi_shaped_line_free(l); amdt_bidi_line_free(line); return status;
}
