#include "amdt_bidi_shape.h"
#include "amdt_grow.h"
#include <hb.h>
#include <stdlib.h>
#include <string.h>

struct amdt_bidi_shape_analysis {
    const amdt_display *display;
    amdt_display_unicode *unicode;
    amdt_bidi *bidi;
};
struct amdt_bidi_shaped_line {
    amdt_bidi_shaped_item *items;
    uint32_t count,capacity,width,ascent,descent;
};

void amdt_bidi_shape_analysis_free(amdt_bidi_shape_analysis *a)
{
    if(a) { amdt_display_unicode_free(a->unicode); amdt_bidi_free(a->bidi); free(a); }
}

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
/* Scan exactly one EGC. Directional and other format characters are ordinary
 * text: their effect is already in the resolved levels of the paragraph, and
 * HarfBuzz gives the invisible ones no width. Controls have no glyph and get a
 * substitute. The first explicit script of a mixed cluster names it. */
static amdt_status egc_script(const char *s,const unsigned char *flags,uint32_t end,
                              uint32_t *pos,hb_script_t *out,uint8_t *substitute)
{
    hb_unicode_funcs_t *u=hb_unicode_funcs_get_default();
    hb_script_t script=HB_SCRIPT_COMMON;
    *substitute=AMDT_SHAPED_TEXT;
    do {
        uint32_t cp=scalar(s,pos);
        hb_script_t sc;
        if(cp>=0x20 && cp<0x7f) { /* most text: no property lookup */
            if(script==HB_SCRIPT_COMMON && ((cp|32u)>='a' && (cp|32u)<='z')) script=HB_SCRIPT_LATIN;
            continue;
        }
        sc=hb_unicode_script(u,cp);
        if((cp>=10 && cp<=13) || cp==0x85 || cp==0x2028 || cp==0x2029)
            return AMDT_RENDER_ERROR; /* the caller ends lines there */
        if(cp=='\t') *substitute=AMDT_SHAPED_BLANK;
        else if(hb_unicode_general_category(u,cp)==HB_UNICODE_GENERAL_CATEGORY_CONTROL)
            *substitute=AMDT_SHAPED_MISSING;
#ifdef AMDT_WITHOUT_BIDI
        /* Better a mark than letters in the wrong order. The three are the
         * right-to-left characters that several scripts share. */
        else if(hb_script_get_horizontal_direction(sc)==HB_DIRECTION_RTL ||
                cp==0x61b || cp==0x61f || cp==0x640) *substitute=AMDT_SHAPED_MISSING;
#endif
        if(script==HB_SCRIPT_COMMON && sc!=HB_SCRIPT_INHERITED && sc!=HB_SCRIPT_UNKNOWN) script=sc;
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
    return a->substitute==b->substitute && a->script_tag==b->script_tag && a->style.flags==b->style.flags &&
           a->style.heading_level==b->style.heading_level && a->link==b->link && a->image==b->image;
}
static amdt_status push(amdt_bidi_shaped_line *l,amdt_bidi_shaped_item item,amdt_hb_run *run)
{
    amdt_status status=AMDT_LIMIT;
    if(run->x_advance<=UINT32_MAX-l->width)
        status=amdt_grow(&l->items,&l->capacity,l->count,AMDT_UNLIMITED,sizeof(*l->items));
    if(status!=AMDT_OK) { amdt_hb_run_free(run); return status; }
    item.x=l->width; item.run=run; l->width+=(uint32_t)run->x_advance;
    if(run->ascent>l->ascent) l->ascent=run->ascent;
    if(run->descent>l->descent) l->descent=run->descent;
    l->items[l->count++]=item; return AMDT_OK;
}
/* Shape one range with one face. *out stays NULL, with AMDT_OK, when the face
 * cannot show it: a missing glyph, or geometry no caret could follow. */
static amdt_status piece(const amdt_hb_font *f,const amdt_bidi_run *b,const char *s,
                         const unsigned char *flags,const amdt_bidi_shaped_item *item,
                         amdt_hb_run **out)
{
    amdt_hb_run *run=NULL;
    amdt_status status;
    uint32_t i;
    int64_t advance=0;
    *out=NULL;
    status=amdt_hb_shape_range(f,s+b->offset,b->length,item->offset-b->offset,item->length,
                               b->level&1?AMDT_HB_RTL:AMDT_HB_LTR,item->script_tag,&run);
    if(status!=AMDT_OK) return status;
    if(run->missing || !run->count || run->x_advance<0) goto unusable;
    /* HarfBuzz can report clusters finer than the caret positions. */
    for(i=0;i<run->count;i++)
        while(run->glyphs[i].cluster && !boundary(flags,item->offset+run->glyphs[i].cluster))
            run->glyphs[i].cluster--;
    if(run->glyphs[b->level&1?run->count-1:0].cluster!=0) goto unusable;
    for(i=0;i<run->count;i++) {
        if(run->glyphs[i].y_advance) goto unusable;
        advance+=run->glyphs[i].x_advance;
        if(i+1==run->count || run->glyphs[i+1].cluster!=run->glyphs[i].cluster) {
            if(advance<0) goto unusable;
            advance=0;
        }
    }
    *out=run; return AMDT_OK;
unusable:
    amdt_hb_run_free(run); return AMDT_OK;
}
/* One visible mark per grapheme, or blank columns for a tab. The text itself
 * is untouched: copying and searching still see the original characters. */
static amdt_status substitute(amdt_bidi_shaped_line *l,amdt_bidi_shaped_item item,uint8_t level,
                              const unsigned char *flags,const amdt_bidi_shape_fonts *fonts)
{
    static const char *const marks[]={"\xe2\x96\xa1","\xef\xbf\xbd","?"},*const blanks[]={" "};
    int blank=item.substitute==AMDT_SHAPED_BLANK;
    const char *const *list=blank?blanks:marks;
    unsigned m,k,kinds=blank?1:3;
    amdt_hb_run *unit=NULL,*run=NULL;
    uint32_t *clusters,count=0,i,advance;
    amdt_status status=AMDT_OK;
    for(m=0;m<kinds && !unit;m++) for(k=0;k<AMDT_BIDI_SHAPE_FACE_LIMIT && !unit;k++) {
        const void *cookie=NULL;
        const amdt_hb_font *f=fonts->select(fonts->context,item.style,k,&cookie);
        if(!f) continue;
        status=amdt_hb_shape(f,list[m],strlen(list[m]),AMDT_HB_LTR,&unit);
        if(status!=AMDT_OK) return status;
        if(unit->missing || unit->count!=1 || unit->x_advance<=0 || unit->glyphs[0].y_advance) {
            amdt_hb_run_free(unit); unit=NULL;
        } else item.face_cookie=cookie;
    }
    if(!unit) return AMDT_RENDER_ERROR; /* no font has even a question mark */
    clusters=malloc((size_t)item.length*sizeof(*clusters));
    if(!clusters) { amdt_hb_run_free(unit); return AMDT_OUT_OF_MEMORY; }
    for(i=0;i<item.length;i++) if(!i || boundary(flags,item.offset+i)) clusters[count++]=i;
    if(level&1) for(i=0;i<count/2;i++) {
        uint32_t t=clusters[i]; clusters[i]=clusters[count-1-i]; clusters[count-1-i]=t;
    }
    advance=(uint32_t)unit->x_advance*(blank?AMDT_DEFAULT_TAB_COLUMNS:1u);
    status=amdt_hb_run_repeat(unit,clusters,count,advance,level&1?AMDT_HB_RTL:AMDT_HB_LTR,&run);
    free(clusters); amdt_hb_run_free(unit);
    return status==AMDT_OK?push(l,item,run):status;
}
/* A picture is one glyph that stands on the baseline. */
static amdt_status picture(amdt_bidi_shaped_line *l,amdt_bidi_shaped_item item,uint8_t level,
                           const amdt_bidi_shape_fonts *fonts)
{
    amdt_hb_glyph glyph={0};
    amdt_hb_run unit={0},*run=NULL;
    uint32_t width,height,cluster=0;
    amdt_status status;
    if(!amdt_picture_fit(fonts->pictures,item.image,fonts->room/64u,&width,&height)) return AMDT_RENDER_ERROR;
    unit.glyphs=&glyph; unit.count=1; unit.ascent=height*64u;
    status=amdt_hb_run_repeat(&unit,&cluster,1,width*64u,level&1?AMDT_HB_RTL:AMDT_HB_LTR,&run);
    return status==AMDT_OK?push(l,item,run):status;
}
enum { FACE_UNKNOWN=0, FACE_NONE=255 }; /* otherwise candidate + 1 */
static amdt_status shape_item(amdt_bidi_shaped_line *l,amdt_bidi_shaped_item *item,
                              const amdt_bidi_run *b,const char *s,const unsigned char *flags,
                              const amdt_bidi_shape_fonts *fonts,unsigned char *faces)
{
    typedef struct { uint32_t offset,length; unsigned char face; } group;
    group *groups=NULL;
    uint32_t count=0,capacity=0,pos,end=item->offset+item->length,i;
    unsigned k;
    amdt_hb_run *run;
    amdt_status status;
    if(item->substitute==AMDT_SHAPED_PICTURE) return picture(l,*item,b->level,fonts);
    if(item->substitute) return substitute(l,*item,b->level,flags,fonts);
    for(k=0;k<AMDT_BIDI_SHAPE_FACE_LIMIT;k++) {
        const void *cookie=NULL;
        const amdt_hb_font *f=fonts->select(fonts->context,item->style,k,&cookie);
        if(!f) continue;
        status=piece(f,b,s,flags,item,&run);
        if(status!=AMDT_OK) return status;
        if(run) { item->face_cookie=cookie; return push(l,*item,run); }
    }
    /* No single face has it all: choose one for every grapheme and shape
     * neighbours with the same face together. */
    for(pos=item->offset;pos<end;) {
        amdt_bidi_shaped_item one=*item;
        unsigned char face;
        one.offset=pos;
        do { ++pos; } while(pos<end && !boundary(flags,pos));
        one.length=pos-one.offset;
        face=faces?faces[one.offset]:FACE_UNKNOWN;
        if(face==FACE_UNKNOWN) {
            face=FACE_NONE;
            for(k=0;k<AMDT_BIDI_SHAPE_FACE_LIMIT && face==FACE_NONE;k++) {
                const void *cookie=NULL;
                const amdt_hb_font *f=fonts->select(fonts->context,item->style,k,&cookie);
                if(!f) continue;
                status=piece(f,b,s,flags,&one,&run);
                if(status!=AMDT_OK) goto done;
                if(run) { face=(unsigned char)(k+1); amdt_hb_run_free(run); }
            }
            if(faces) faces[one.offset]=face;
        }
        if(count && groups[count-1].face==face) groups[count-1].length+=one.length;
        else {
            status=amdt_grow(&groups,&capacity,count,AMDT_UNLIMITED,sizeof(*groups));
            if(status!=AMDT_OK) goto done;
            groups[count++]=(group){one.offset,one.length,face};
        }
    }
    status=AMDT_OK;
    for(i=0;i<count && status==AMDT_OK;i++) {
        const group *g=&groups[b->level&1?count-1-i:i];
        amdt_bidi_shaped_item part=*item;
        part.offset=g->offset; part.length=g->length; run=NULL;
        if(g->face!=FACE_NONE) {
            const amdt_hb_font *f=fonts->select(fonts->context,item->style,g->face-1u,&part.face_cookie);
            status=f?piece(f,b,s,flags,&part,&run):AMDT_RENDER_ERROR;
            if(status!=AMDT_OK) break;
        }
        if(run) status=push(l,part,run);
        else { part.substitute=AMDT_SHAPED_MISSING; status=substitute(l,part,b->level,flags,fonts); }
    }
done:
    free(groups); return status;
}
amdt_status amdt_bidi_shape_line(const amdt_bidi_shape_analysis *a,uint32_t paragraph,
                                 uint32_t offset,uint32_t length,const amdt_bidi_shape_fonts *fonts,
                                 amdt_bidi_shaped_line **out)
{ return amdt_bidi_shape_line_cached(a,paragraph,offset,length,fonts,NULL,out); }
amdt_status amdt_bidi_shape_line_cached(const amdt_bidi_shape_analysis *a,uint32_t paragraph,
                                        uint32_t offset,uint32_t length,const amdt_bidi_shape_fonts *fonts,
                                        unsigned char *faces,amdt_bidi_shaped_line **out)
{
    amdt_bidi_shaped_line *l=NULL;
    amdt_bidi_shaped_item *parts=NULL; /* unshaped items of one directional run */
    uint32_t count,capacity=0;
    amdt_bidi_line *line=NULL;
    const amdt_bidi_paragraph *p;
    amdt_view text;
    size_t n;
    const unsigned char *flags;
    uint32_t i;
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
    status=amdt_bidi_build_line(a->bidi,paragraph,offset,length,&line);
    if(status!=AMDT_OK) return status;
    status=AMDT_OUT_OF_MEMORY;
    l=calloc(1,sizeof(*l));
    if(!l) goto done;
    for(i=0;i<amdt_bidi_run_count(line);i++) {
        const amdt_bidi_run *b=amdt_bidi_get_run(line,i);
        uint32_t end=b->offset+b->length,pos=b->offset,j;
        hb_script_t current=HB_SCRIPT_COMMON,sc;
        uint8_t kind;
        amdt_bidi_shaped_item known={0};
        count=0;
        /* The edge of a directional run may cut a grapheme (an Arabic number
         * sign before a Latin letter): each part is then a unit of its own. */
        /* Leading Common/Inherited EGCs take the first explicit script in
         * this directional run. Subsequent ones inherit the previous. */
        while(pos<end && current==HB_SCRIPT_COMMON) {
            status=egc_script(text.data,flags,end,&pos,&current,&kind);
            if(status!=AMDT_OK) goto done;
        }
        pos=b->offset;
        while(pos<end) {
            amdt_bidi_shaped_item item={0};
            item.offset=pos; item.level=b->level;
            status=egc_script(text.data,flags,end,&pos,&sc,&item.substitute);
            if(status!=AMDT_OK) goto done;
            if(sc!=HB_SCRIPT_COMMON) current=sc;
            item.script_tag=(uint32_t)hb_script_to_iso15924_tag(current);
            item.length=pos-item.offset;
            if(item.offset>=known.offset && pos<=known.offset+known.length) {
                item.style=known.style; item.link=known.link; item.image=known.image;
            } else {
                const amdt_display_run *r;
                status=metadata(a->display,item.offset,pos,&item);
                if(status!=AMDT_OK) goto done;
                /* Good for the rest of the same display run. */
                r=amdt_display_get_run(a->display,run_at(a->display,item.offset));
                if(r->flags&AMDT_DISPLAY_PICTURE) item.substitute=AMDT_SHAPED_PICTURE;
                known=item; known.offset=r->offset; known.length=pos<=r->offset+r->length?r->length:0;
            }
            if(count && same_item(&parts[count-1],&item)) parts[count-1].length+=item.length;
            else {
                status=amdt_grow(&parts,&capacity,count,AMDT_UNLIMITED,sizeof(*parts));
                if(status!=AMDT_OK) goto done;
                parts[count++]=item;
            }
        }
        /* Only the order of the items is visual. Each one is shaped in logical
         * order with explicit direction and context, never reversed UTF-8. */
        for(j=0;j<count;j++) {
            status=shape_item(l,&parts[b->level&1?count-1-j:j],b,text.data,flags,fonts,faces);
            if(status!=AMDT_OK) goto done;
        }
    }
    *out=l; l=NULL; status=AMDT_OK;
done:
    free(parts); amdt_bidi_shaped_line_free(l); amdt_bidi_line_free(line); return status;
}
