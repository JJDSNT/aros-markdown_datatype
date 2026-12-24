#include "amdt_cairo.h"
#include "amdt_syntax.h"
#include "amdt_hb.h"
#include "amdt_grow.h"
#ifdef AMDT_WITH_BIDI_SHAPING
#include "amdt_cairo_bidi_internal.h"
#include "amdt_unicode.h"
#include <hb.h>
#endif
#ifdef AMDT_WITH_UNIBREAK
#include "amdt_unicode.h"
#include "amdt_itemize.h"
#endif

#include <cairo.h>
#include <cairo-ft.h>
#include <ft2build.h>
#include FT_FREETYPE_H

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define IMAGE_LIMIT 4096u
#define FONT_LIMIT (64u * 1024u * 1024u)
#define RENDER_FRAGMENT_LIMIT 100000u
#define RENDER_LINE_LIMIT 100000u
#define INK_INDEX_MIN_LINES 32u
#define INK_INDEX_COORD_LIMIT (1u<<20)
#define INK_GUARD 4

typedef struct { int32_t top,bottom,prefix_bottom,suffix_top; } ink_extent;

typedef struct {
    FT_Library library;
    FT_Face face;
    unsigned char *bytes;
} ft_owner;

struct amdt_cairo_font {
    amdt_hb_font *hb;
    cairo_font_face_t *face;
    uint32_t size;
    uint32_t reach; /* pixels any glyph can draw away from its origin */
    long far,upem; /* the face's furthest extent and its units, for reach */
};

/* The face's own bounds, but not below twice the size: some fonts state none,
 * or too little. Only used to skip what is out of view. */
static uint32_t reach_of(long far,long upem,uint32_t pixel_size)
{
    uint32_t reach=2u*pixel_size;
    if(upem>0 && far>0 && far/upem<64 && (uint32_t)(far*pixel_size/upem)+1u>reach)
        reach=(uint32_t)(far*pixel_size/upem)+1u;
    return reach;
}

struct amdt_cairo_page {
    const amdt_document *doc;
    amdt_cairo_fonts fonts;
    amdt_layout *layout;
    unsigned char **syntax; /* immutable per-code-leaf byte classes */
    uint32_t syntax_base,syntax_count; /* compact range for subtree layouts */
    ink_extent *ink; /* best-effort page-local vertical index */
    uint32_t width, padding;
#ifdef AMDT_WITH_BIDI_SHAPING
    int literal_unicode; /* isolated source-order units, not prose UAX #9 */
#endif
};

struct amdt_cairo_bitmap {
    cairo_surface_t *surface;
    uint32_t width, height;
};

static cairo_user_data_key_t owner_key;

static amdt_status cstatus(cairo_status_t status)
{
    if (status==CAIRO_STATUS_SUCCESS) return AMDT_OK;
    if (status==CAIRO_STATUS_NO_MEMORY) return AMDT_OUT_OF_MEMORY;
    return AMDT_RENDER_ERROR;
}

/* Cairo may keep a scaled font cached after a context/face reference goes
 * away. Attach the FT library, face and backing bytes to the Cairo face
 * itself, rather than destroying them when our wrapper is released. */
static void ft_owner_free(void *p)
{
    ft_owner *o=p;
    if (!o) return;
    if (o->face) FT_Done_Face(o->face);
    if (o->library) FT_Done_FreeType(o->library);
    free(o->bytes);
    free(o);
}

amdt_status amdt_cairo_font_create(const void *bytes, size_t length, uint32_t face_index,
                                  uint32_t pixel_size, amdt_cairo_font **out)
{
    amdt_cairo_font *f=NULL;
    ft_owner *owner=NULL;
    FT_Face owner_face;
    amdt_status status;
    if (!out) return AMDT_INVALID_ARGUMENT;
    *out=NULL;
    if (!bytes || !length || !pixel_size || pixel_size>512 || face_index>INT32_MAX)
        return AMDT_INVALID_ARGUMENT;
    if (length>FONT_LIMIT || length>LONG_MAX) return AMDT_LIMIT;
    f=calloc(1,sizeof(*f));
    owner=calloc(1,sizeof(*owner));
    if (!f || !owner) { status=AMDT_OUT_OF_MEMORY; goto done; }
    status=amdt_hb_font_create(bytes,length,face_index,pixel_size,&f->hb);
    if (status!=AMDT_OK) goto done;
    owner->bytes=malloc(length);
    if (!owner->bytes) { status=AMDT_OUT_OF_MEMORY; goto done; }
    memcpy(owner->bytes,bytes,length);
    if (FT_Init_FreeType(&owner->library) ||
        FT_New_Memory_Face(owner->library,owner->bytes,(FT_Long)length,
                           (FT_Long)face_index,&owner->face) ||
        !FT_IS_SCALABLE(owner->face)) {
        status=AMDT_RENDER_ERROR; goto done;
    }
    f->face=cairo_ft_font_face_create_for_ft_face(owner->face,FT_LOAD_NO_HINTING|FT_LOAD_NO_BITMAP);
    status=cstatus(cairo_font_face_status(f->face));
    if (status!=AMDT_OK) goto done;
    status=cstatus(cairo_font_face_set_user_data(f->face,&owner_key,owner,ft_owner_free));
    if (status!=AMDT_OK) goto done;
    owner_face=owner->face;
    owner=NULL; /* transferred even if Cairo later retains the face */
    f->size=pixel_size;
    {
        const FT_BBox *b=&owner_face->bbox;
        FT_Pos far=b->yMax;
        if(-b->yMin>far) far=-b->yMin;
        if(b->xMax>far) far=b->xMax;
        if(-b->xMin>far) far=-b->xMin;
        f->far=(long)far; f->upem=(long)owner_face->units_per_EM;
        f->reach=reach_of(f->far,f->upem,pixel_size);
    }
    *out=f; f=NULL;
done:
    amdt_cairo_font_free(f);
    ft_owner_free(owner);
    return status;
}

amdt_status amdt_cairo_font_derive(const amdt_cairo_font *base, uint32_t pixel_size,
                                   amdt_cairo_font **out)
{
    amdt_cairo_font *f;
    amdt_status status;
    if (!out) return AMDT_INVALID_ARGUMENT;
    *out=NULL;
    if (!base || !pixel_size || pixel_size>512) return AMDT_INVALID_ARGUMENT;
    if (!(f=calloc(1,sizeof(*f)))) return AMDT_OUT_OF_MEMORY;
    status=amdt_hb_font_derive(base->hb,pixel_size,&f->hb);
    if (status!=AMDT_OK) { free(f); return status; }
    f->face=cairo_font_face_reference(base->face); /* Cairo sizes the face per use */
    f->size=pixel_size; f->far=base->far; f->upem=base->upem;
    f->reach=reach_of(f->far,f->upem,pixel_size);
    *out=f; return AMDT_OK;
}

int amdt_cairo_font_has(const amdt_cairo_font *f, uint32_t codepoint)
{
    return f && amdt_hb_font_has(f->hb,codepoint);
}

void amdt_cairo_font_free(amdt_cairo_font *f)
{
    if (!f) return;
    if (f->face) cairo_font_face_destroy(f->face);
    amdt_hb_font_free(f->hb);
    free(f);
}

static const amdt_cairo_font *select_font(const amdt_cairo_fonts *fonts, amdt_style s)
{
    if (s.flags&AMDT_STYLE_CODE) return fonts->mono?fonts->mono:fonts->regular;
    if (s.heading_level) {
        if (s.heading_level<=6 && fonts->headings[s.heading_level-1])
            return fonts->headings[s.heading_level-1];
        if (fonts->bold) return fonts->bold;
    }
    if ((s.flags&(AMDT_STYLE_EMPHASIS|AMDT_STYLE_STRONG))==
        (AMDT_STYLE_EMPHASIS|AMDT_STYLE_STRONG) && fonts->bold_italic) return fonts->bold_italic;
    if ((s.flags&AMDT_STYLE_STRONG) && fonts->bold) return fonts->bold;
    if ((s.flags&AMDT_STYLE_EMPHASIS) && fonts->italic) return fonts->italic;
    return fonts->regular;
}

/* Fallback i for a style: a face of a family, else the single face. */
static const amdt_cairo_font *fallback_font(const amdt_cairo_fonts *fonts,amdt_style s,uint32_t i)
{
    if(i>=AMDT_CAIRO_FALLBACK_LIMIT) return NULL;
    if(fonts->fallback_families[i] && fonts->fallback_families[i]->regular)
        return select_font(fonts->fallback_families[i],s);
    return fonts->fallbacks[i];
}

/* The same deterministic whole-span selection serves layout, drawing and
 * carets. Retry only a missing glyph, never unsupported direction/script,
 * OOM or invalid input. A fallback has its own exact face and metrics. */
static amdt_status shape_single(const amdt_cairo_fonts *fonts,amdt_style style,
                              const char *s,size_t n,const amdt_cairo_font **selected,
                              amdt_hb_run **run)
{
    const amdt_cairo_font *primary=select_font(fonts,style);
    uint32_t i;
    *selected=NULL; *run=NULL;
    if(!primary) return AMDT_INVALID_ARGUMENT;
    for(i=0;i<=AMDT_CAIRO_FALLBACK_LIMIT;++i) {
        const amdt_cairo_font *font=i?fallback_font(fonts,style,i-1):primary;
        amdt_status status;
        if(!font || (i && font==primary)) continue;
        status=amdt_hb_shape_ltr_span(font->hb,s,n,run);
        if(status!=AMDT_OK) return status;
        if(!(*run)->missing) { *selected=font; return AMDT_OK; }
        amdt_hb_run_free(*run); *run=NULL;
    }
    return AMDT_RENDER_ERROR;
}
/* Composite spans keep one logical fragment and a monotone flattened
 * cluster map. A glyph always carries the face that produced its ID.
 * Single-span path keeps its original allocation and drawing behavior. */
typedef struct {
    amdt_hb_run *run;
    const amdt_cairo_font *font;
    const amdt_cairo_font **faces; /* NULL: all glyphs belong to font */
    int cjk;
#ifdef AMDT_WITH_BIDI_SHAPING
    int escaped; /* visual label for one original grapheme; cluster 0 */
#endif
} shaped_span;

static void span_free(shaped_span *span)
{
    amdt_hb_run_free(span->run); free(span->faces);
    memset(span,0,sizeof(*span));
}

#ifdef AMDT_WITH_UNIBREAK
#define COMPOSITE_GLYPH_LIMIT 262144u
typedef struct {
    amdt_hb_run *run;
    const amdt_cairo_font *font;
} shaped_item;

static amdt_status shape_mixed(const amdt_cairo_fonts *fonts,amdt_style style,
                               const char *s,size_t n,shaped_span *out)
{
    amdt_script_items items={0};
    shaped_item *parts=NULL;
    shaped_span span={0};
    uint32_t i,j,k=0,count=0;
    amdt_status status=amdt_itemize_ltr(s,n,&items);
    if(status!=AMDT_OK) return status;
    if(items.count<2) { status=AMDT_RENDER_ERROR; goto done; }
    parts=calloc(items.count,sizeof(*parts));
    span.run=calloc(1,sizeof(*span.run));
    if(!parts || !span.run) { status=AMDT_OUT_OF_MEMORY; goto done; }
    span.run->direction=AMDT_HB_LTR;
    span.cjk=items.cjk;
    for(i=0;i<items.count;++i) {
        const amdt_script_item *item=&items.items[i];
        amdt_hb_run *r;
        status=shape_single(fonts,style,s+item->offset,item->length,&parts[i].font,&parts[i].run);
        if(status!=AMDT_OK) goto done;
        r=parts[i].run;
        if(!r->count || r->glyphs[0].cluster!=0 || r->count>COMPOSITE_GLYPH_LIMIT-count ||
           r->x_advance>UINT32_MAX-span.run->x_advance) {
            status=AMDT_RENDER_ERROR; goto done;
        }
        /* Horizontal item concatenation has one baseline. Do not accept
         * vertical advances or negative cluster widths in this profile. */
        {
            int64_t advance=0;
            for(j=0;j<r->count;++j) {
                uint32_t at=item->offset+r->glyphs[j].cluster;
                if(r->glyphs[j].y_advance || (at && !(items.boundaries[at-1]&AMDT_U_GRAPHEME))) {
                    status=AMDT_RENDER_ERROR; goto done;
                }
                advance+=r->glyphs[j].x_advance;
                if(j+1==r->count || r->glyphs[j+1].cluster!=r->glyphs[j].cluster) {
                    if(advance<0) { status=AMDT_RENDER_ERROR; goto done; }
                    advance=0;
                }
            }
        }
        count+=r->count;
        span.run->x_advance+=r->x_advance;
        if(r->ascent>span.run->ascent) span.run->ascent=r->ascent;
        if(r->descent>span.run->descent) span.run->descent=r->descent;
    }
    span.run->glyphs=malloc((size_t)count*sizeof(*span.run->glyphs));
    span.faces=malloc((size_t)count*sizeof(*span.faces));
    if(!span.run->glyphs || !span.faces) { status=AMDT_OUT_OF_MEMORY; goto done; }
    span.run->count=count; span.font=parts[0].font;
    for(i=0;i<items.count;++i) {
        const amdt_hb_run *r=parts[i].run;
        for(j=0;j<r->count;++j,++k) {
            span.run->glyphs[k]=r->glyphs[j];
            span.run->glyphs[k].cluster+=items.items[i].offset;
            span.faces[k]=parts[i].font;
        }
    }
    *out=span; memset(&span,0,sizeof(span)); status=AMDT_OK;
done:
    if(parts) for(i=0;i<items.count;++i) amdt_hb_run_free(parts[i].run);
    free(parts); amdt_script_items_free(&items); span_free(&span); return status;
}
#endif

static amdt_status shape_span(const amdt_cairo_fonts *fonts,amdt_style style,
                              const char *s,size_t n,shaped_span *span)
{
    amdt_status status;
    memset(span,0,sizeof(*span));
    status=shape_single(fonts,style,s,n,&span->font,&span->run);
#ifdef AMDT_WITH_UNIBREAK
    /* Only mixed-script text needs the new itemizer. Existing single
     * script missing-glyph failures and unsupported direction stay errors. */
    if(status==AMDT_RENDER_ERROR && !amdt_hb_single_ltr_span(s,n))
        status=shape_mixed(fonts,style,s,n,span);
#endif
    return status;
}

static int measure_span(void *context,const char *s,size_t n,amdt_style style,amdt_metrics *m)
{
    shaped_span span={0};
    if(shape_span(context,style,s,n,&span)!=AMDT_OK) return 0;
    m->bytes=n; m->advance=(uint32_t)span.run->x_advance;
    m->ascent=span.run->ascent; m->descent=span.run->descent;
    span_free(&span); return 1;
}

#ifdef AMDT_WITH_BIDI_SHAPING
/* Code is source-ordered, not a bidi paragraph. Only contiguous letters
 * of the same RTL script (with their grapheme marks) form an RTL island.
 * Punctuation, digits and ASCII syntax do not enter that island.
 * Visible labels for controls and unrenderable graphemes are display
 * metadata; the immutable original leaf and selection offsets never change. */
typedef struct { hb_script_t script; int rtl,escape,nonascii; } literal_class;
typedef struct {
    const amdt_cairo_fonts *fonts;
    unsigned char *flags;
    size_t length,used,no_group_end;
    const char *chunk;
    amdt_status error;
} literal_measure_context;

/* Input is valid UTF-8 from the immutable document or the boundary adapter. */
static uint32_t literal_scalar(const char *s,size_t *at)
{
    const unsigned char *p=(const unsigned char *)s+*at;
    uint32_t cp=p[0]; unsigned n=1,i;
    if(cp>=0xc0 && cp<0xe0) { n=2; cp&=31u; }
    else if(cp>=0xe0 && cp<0xf0) { n=3; cp&=15u; }
    else if(cp>=0xf0) { n=4; cp&=7u; }
    for(i=1;i<n;i++) cp=(cp<<6)|(p[i]&63u);
    *at+=n; return cp;
}
static int literal_mark(hb_unicode_general_category_t c)
{
    return c==HB_UNICODE_GENERAL_CATEGORY_NON_SPACING_MARK ||
           c==HB_UNICODE_GENERAL_CATEGORY_SPACING_MARK ||
           c==HB_UNICODE_GENERAL_CATEGORY_ENCLOSING_MARK;
}
static int literal_letter(hb_unicode_general_category_t c)
{
    return c==HB_UNICODE_GENERAL_CATEGORY_LOWERCASE_LETTER ||
           c==HB_UNICODE_GENERAL_CATEGORY_UPPERCASE_LETTER ||
           c==HB_UNICODE_GENERAL_CATEGORY_TITLECASE_LETTER ||
           c==HB_UNICODE_GENERAL_CATEGORY_OTHER_LETTER ||
           c==HB_UNICODE_GENERAL_CATEGORY_MODIFIER_LETTER;
}
static int literal_control(uint32_t cp,hb_unicode_general_category_t c)
{
    /* Bidi_Control explicitly, even with older host Unicode properties.
     * Cf/Cc/LS/PS also receive labels (including ZWJ/ZWNJ, BOM, SHY).
     * CGJ and variation selectors are visible conservatively in source. */
    return cp==0x061c || cp==0x200e || cp==0x200f ||
           (cp>=0x202a && cp<=0x202e) || (cp>=0x2066 && cp<=0x2069) ||
           cp==0x034f || (cp>=0xfe00 && cp<=0xfe0f) || (cp>=0xe0100 && cp<=0xe01ef) ||
           c==HB_UNICODE_GENERAL_CATEGORY_FORMAT || c==HB_UNICODE_GENERAL_CATEGORY_CONTROL ||
           c==HB_UNICODE_GENERAL_CATEGORY_LINE_SEPARATOR || c==HB_UNICODE_GENERAL_CATEGORY_PARAGRAPH_SEPARATOR;
}
static literal_class literal_classify(const char *s,size_t n)
{
    literal_class cl={HB_SCRIPT_COMMON,0,0,0};
    hb_unicode_funcs_t *u=hb_unicode_funcs_get_default();
    size_t i=0; int rtl_possible=1,base=0;
    while(i<n) {
        uint32_t cp=literal_scalar(s,&i);
        hb_script_t script=hb_unicode_script(u,cp);
        hb_unicode_general_category_t cat=hb_unicode_general_category(u,cp);
        if(cp>=0x80) cl.nonascii=1;
        if(literal_control(cp,cat)) cl.escape=1;
        if(literal_mark(cat)) {
            if(!base) cl.escape=1; /* orphan mark, including invisible standalone marks */
            continue;
        }
        /* These two letters extend the grapheme before them. After a letter of
         * another script no font can shape that as one unit. */
        if((cp==0x0e33 || cp==0x0eb3) && cl.script!=script) cl.escape=1;
        base=1;
        if(!literal_letter(cat) || hb_script_get_horizontal_direction(script)!=HB_DIRECTION_RTL)
            rtl_possible=0;
        if(script!=HB_SCRIPT_COMMON && script!=HB_SCRIPT_INHERITED) {
            if(cl.script!=HB_SCRIPT_COMMON && cl.script!=script) rtl_possible=0;
            cl.script=script;
        }
    }
    cl.rtl=rtl_possible && base;
    return cl;
}
/* Direct island shaping. Try the code face, then regular, then explicit
 * fallback faces. A missing glyph is never passed to Cairo. */
static amdt_status literal_direct(const amdt_cairo_fonts *fonts,amdt_style style,
                                  const char *s,size_t n,int rtl,shaped_span *out)
{
    const amdt_cairo_font *primary=select_font(fonts,style);
    uint32_t i;
    for(i=0;i<AMDT_CAIRO_FALLBACK_LIMIT+2u;i++) {
        const amdt_cairo_font *f=i==0?primary:i==1?fonts->regular:fallback_font(fonts,style,i-2);
        amdt_hb_run *r=NULL;
        amdt_status status;
        uint32_t j=0;
        int valid=1;
        if(!f || (i && f==primary) || (i>1 && f==fonts->regular)) continue;
        status=amdt_hb_shape(f->hb,s,n,rtl?AMDT_HB_RTL:AMDT_HB_LTR,&r);
        if(status!=AMDT_OK) return status;
        if(!r->count || r->missing || r->x_advance<=0 || r->x_advance>UINT32_MAX ||
           r->glyphs[rtl?r->count-1:0].cluster!=0) valid=0;
        while(valid && j<r->count) {
            uint32_t cluster=r->glyphs[j].cluster;
            int64_t advance=0;
            do {
                if(r->glyphs[j].y_advance) valid=0;
                advance+=r->glyphs[j++].x_advance;
            } while(j<r->count && r->glyphs[j].cluster==cluster);
            if(advance<0) valid=0;
        }
        if(valid) { out->run=r; out->font=f; return AMDT_OK; }
        amdt_hb_run_free(r);
    }
    return AMDT_RENDER_ERROR;
}
static amdt_status literal_escape(const amdt_cairo_fonts *fonts,amdt_style style,
                                  const char *s,size_t n,shaped_span *out)
{
    char *label;
    size_t i=0,len=0,cap;
    amdt_status status;
    uint32_t j;
    /* At most eleven ASCII bytes per scalar. Do not create an unbounded
     * expansion of a pathological combining sequence; fail atomically. */
    if(n>AMDT_UNICODE_SPAN_LIMIT) return AMDT_LIMIT;
    cap=n*11u+1u;
    if(cap>AMDT_UNICODE_SPAN_LIMIT+1u) cap=AMDT_UNICODE_SPAN_LIMIT+1u;
    label=malloc(cap);
    if(!label) return AMDT_OUT_OF_MEMORY;
    while(i<n) {
        uint32_t cp=literal_scalar(s,&i);
        int written=snprintf(label+len,cap-len,"[U+%04lX]",(unsigned long)cp);
        if(written<0 || (size_t)written>=cap-len) { free(label); return AMDT_LIMIT; }
        len+=(size_t)written;
    }
    status=literal_direct(fonts,style,label,len,0,out); free(label);
    if(status==AMDT_OK) {
        for(j=0;j<out->run->count;j++) out->run->glyphs[j].cluster=0;
        out->escaped=1;
    }
    return status;
}
/* Exact unit shape is reused for measurement, raster and retained stops. */
static amdt_status literal_exact(const amdt_cairo_fonts *fonts,amdt_style style,
                                 const char *s,size_t n,int allow_escape,shaped_span *out)
{
    literal_class cl=literal_classify(s,n);
    amdt_status status=AMDT_RENDER_ERROR;
    memset(out,0,sizeof(*out));
    if(!cl.escape) {
        if(!cl.rtl) {
            status=shape_span(fonts,style,s,n,out);
            if(status==AMDT_OK && out->run->count && out->run->x_advance>0) return status;
            if(status==AMDT_OK) { span_free(out); status=AMDT_RENDER_ERROR; }
            if(status!=AMDT_RENDER_ERROR) return status;
        }
        status=literal_direct(fonts,style,s,n,cl.rtl,out);
        if(status!=AMDT_RENDER_ERROR) return status;
    }
    return allow_escape?literal_escape(fonts,style,s,n,out):AMDT_RENDER_ERROR;
}
static size_t literal_grapheme_end(const literal_measure_context *c,size_t p)
{
    do { p++; } while(p<c->length && !(c->flags[p-1]&AMDT_U_GRAPHEME));
    return p;
}
static int literal_clusters_valid(const shaped_span *span,const literal_measure_context *c,size_t start)
{
    uint32_t i;
    for(i=0;i<span->run->count;i++) {
        uint32_t at=span->run->glyphs[i].cluster;
        if(at && !(c->flags[start+at-1]&AMDT_U_GRAPHEME)) return 0;
    }
    return 1;
}
/* Layout requests a suffix of one physical line/tab-delimited segment.
 * Cache its grapheme flags once, then consume consecutive script islands.
 * If an island is missing a glyph, retry by EGC for the rest of that
 * candidate only (no quadratic whole-suffix retry). Tabs pass a plain space. */
static int measure_literal(void *context,const char *s,size_t n,amdt_style style,amdt_metrics *m)
{
    literal_measure_context *c=context;
    shaped_span span={0};
    size_t start,end,first;
    amdt_status status;
    if(!n || n>AMDT_UNICODE_SPAN_LIMIT) { c->error=AMDT_LIMIT; return 0; }
    if(!c->flags || s!=c->chunk+c->used || n!=c->length-c->used) {
        literal_class cl=literal_classify(s,n);
        free(c->flags); c->flags=NULL; c->chunk=NULL; c->length=c->used=c->no_group_end=0;
        /* Preserve the exact legacy raster and fragment shape when safe.
         * The legacy profile rejects RTL and mixed scripts itself. */
        if(!cl.escape && !cl.rtl) {
            status=shape_span(c->fonts,style,s,n,&span);
            if(status==AMDT_OK && span.run->count && span.run->x_advance>0) {
                if(!cl.nonascii) { end=n; goto measured; }
                c->flags=malloc(n);
                if(!c->flags) { span_free(&span); c->error=AMDT_OUT_OF_MEMORY; return 0; }
                status=amdt_unicode_boundaries(s,n,c->flags,n);
                if(status!=AMDT_OK) { span_free(&span); c->error=status; return 0; }
                if(literal_clusters_valid(&span,c,0)) {
                    free(c->flags); c->flags=NULL;
                    end=n; goto measured;
                }
                /* Keep flags and fall through to smaller islands. */
                span_free(&span); status=AMDT_RENDER_ERROR;
            }
            if(status==AMDT_OK) { span_free(&span); status=AMDT_RENDER_ERROR; }
            if(status!=AMDT_RENDER_ERROR) { c->error=status; return 0; }
        }
        if(!c->flags) {
            c->flags=malloc(n);
            if(!c->flags) { c->error=AMDT_OUT_OF_MEMORY; return 0; }
            status=amdt_unicode_boundaries(s,n,c->flags,n);
            if(status!=AMDT_OK) { c->error=status; return 0; }
        }
        c->chunk=s; c->length=n;
    }
    start=c->used; first=literal_grapheme_end(c,start); end=first;
    if(start>=c->no_group_end) {
        literal_class cl=literal_classify(c->chunk+start,first-start);
        if(!cl.escape) while(end<c->length) {
            size_t next=literal_grapheme_end(c,end);
            literal_class q=literal_classify(c->chunk+end,next-end);
            if(q.escape || q.rtl!=cl.rtl || q.script!=cl.script) break;
            end=next;
        }
    }
    status=literal_exact(c->fonts,style,s,end-start,end==first,&span);
    if(status==AMDT_OK && !literal_clusters_valid(&span,c,start)) {
        span_free(&span); status=AMDT_RENDER_ERROR;
    }
    if(status==AMDT_RENDER_ERROR && end>first) {
        c->no_group_end=end; end=first;
        status=literal_exact(c->fonts,style,s,end-start,1,&span);
    }
    if(status==AMDT_OK && !literal_clusters_valid(&span,c,start)) {
        span_free(&span); status=AMDT_RENDER_ERROR;
    }
    if(status!=AMDT_OK) { c->error=status; span_free(&span); return 0; }
    c->used=end; end-=start;
measured:
    m->bytes=end; m->advance=(uint32_t)span.run->x_advance;
    m->ascent=span.run->ascent; m->descent=span.run->descent;
    span_free(&span); return 1;
}
#endif

int amdt_cairo_unicode_breaks_available(void)
{
#ifdef AMDT_WITH_UNIBREAK
    return 1;
#else
    return 0;
#endif
}

#ifdef AMDT_WITH_UNIBREAK
/* Intersect Unicode soft/grapheme boundaries with safe HarfBuzz
 * cluster starts from the full single or itemized LTR span. Never split
 * an unsafe contextual cluster, even at a Unicode opportunity. */
static int same_glyph(const amdt_hb_glyph *whole,const amdt_hb_glyph *part,size_t start)
{
    return whole->glyph==part->glyph && whole->cluster==part->cluster+start &&
           whole->x_advance==part->x_advance && whole->y_advance==part->y_advance &&
           whole->x_offset==part->x_offset && whole->y_offset==part->y_offset;
}

static const amdt_cairo_font *glyph_face(const shaped_span *span,uint32_t i)
{ return span->faces?span->faces[i]:span->font; }

static amdt_status cjk_breaks(void *context,const char *s,size_t n,amdt_style style,
                              unsigned char *out)
{
    shaped_span whole={0};
    amdt_hb_run *run;
    amdt_status status;
    size_t i,start=0;
    uint32_t j=0,matched=0,ascent=0,descent=0;
    int any=0,compatible=1,single_cjk=amdt_hb_cjk_span(s,n);
    memset(out,0,n);
    if(!single_cjk && amdt_hb_single_ltr_span(s,n)) return AMDT_OK;
    status=amdt_unicode_boundaries(s,n,out,n);
    if(status!=AMDT_OK) return status;
    for(i=0;i<n;++i) if(out[i]&AMDT_U_SOFT) { any=1; break; }
    if(!any) { memset(out,0,n); return AMDT_OK; }
    status=shape_span(context,style,s,n,&whole);
    if(status!=AMDT_OK) return status;
    if(!single_cjk && !whole.cjk) { memset(out,0,n); span_free(&whole); return AMDT_OK; }
    run=whole.run;
    any=0;
    for(i=0;i<n;++i) {
        int allowed=0;
        if(out[i]&AMDT_U_SOFT) {
            while(j<run->count && run->glyphs[j].cluster<i+1) ++j;
            if(j<run->count && run->glyphs[j].cluster==i+1) {
                uint32_t k=j;
                allowed=1;
                while(k<run->count && run->glyphs[k].cluster==i+1) {
                    if(run->glyphs[k].flags&AMDT_HB_UNSAFE_BREAK) allowed=0;
                    ++k;
                }
            }
        }
        out[i]=(unsigned char)allowed; any|=allowed;
    }
    /* Verify independent shaping including each exact face. A new line
     * can have smaller metrics than the mixed original; all segment maxima
     * must reproduce the original metrics. No altered punctuation or
     * fallback face is accepted merely because its glyph ID happens to match. */
    if(any) for(i=0;i<n;++i) {
        if(out[i] || i+1==n) {
            shaped_span part={0};
            uint32_t k;
            status=shape_span(context,style,s+start,i+1-start,&part);
            if(status!=AMDT_OK) {
                if(status!=AMDT_OUT_OF_MEMORY) status=AMDT_OK;
                compatible=0; break;
            }
            if(part.run->count>run->count-matched ||
               (!whole.faces && (part.run->ascent!=run->ascent || part.run->descent!=run->descent))) compatible=0;
            else for(k=0;k<part.run->count;++k) {
                if(glyph_face(&whole,matched+k)!=glyph_face(&part,k) ||
                   !same_glyph(&run->glyphs[matched+k],&part.run->glyphs[k],start)) {
                    compatible=0; break;
                }
            }
            if(compatible) {
                matched+=part.run->count;
                if(part.run->ascent>ascent) ascent=part.run->ascent;
                if(part.run->descent>descent) descent=part.run->descent;
            }
            span_free(&part);
            if(!compatible) break;
            start=i+1;
        }
    }
    if(!compatible || (any && (matched!=run->count || ascent!=run->ascent ||
       descent!=run->descent))) memset(out,0,n);
    span_free(&whole); return status;
}
#endif

/* One linear lexical pass per recognized code leaf. MD4C/model coalesces
 * contiguous code text, including literal newlines. Bound extra storage. */
static amdt_status build_syntax(amdt_cairo_page *page,uint32_t root)
{
    uint32_t i,first=0,count=amdt_node_count(page->doc);
    if(root!=AMDT_NONE) {
        const amdt_node *block=amdt_get_node(page->doc,root);
        if(block->kind!=AMDT_CODE_BLOCK || block->first_child==AMDT_NONE) return AMDT_OK;
        first=block->first_child; count=block->last_child-first+1;
    }
    size_t used=0;
    const size_t limit=16u*1024u*1024u;
    for(i=0;i<count;++i) {
        const amdt_node *n=amdt_get_node(page->doc,first+i),*block;
        amdt_language lang;
        amdt_view v;
        if(n->kind!=AMDT_CODE_TEXT) continue;
        block=amdt_get_node(page->doc,n->parent);
        if(!block || block->kind!=AMDT_CODE_BLOCK) continue;
        lang=amdt_syntax_language(amdt_string(page->doc,block->target));
        if(lang==AMDT_LANG_PLAIN) continue;
        v=amdt_string(page->doc,n->text);
        if(!v.length) continue;
        if(!page->syntax) {
            if(count>limit/sizeof(*page->syntax)) return AMDT_LIMIT;
            used=(size_t)count*sizeof(*page->syntax);
            page->syntax=calloc(count,sizeof(*page->syntax));
            if(!page->syntax) return AMDT_OUT_OF_MEMORY;
            page->syntax_base=first; page->syntax_count=count;
        }
        if(v.length>limit-used) return AMDT_LIMIT;
        page->syntax[i]=malloc(v.length);
        if(!page->syntax[i]) return AMDT_OUT_OF_MEMORY;
        used+=v.length;
        amdt_syntax_lex(lang,v.data,v.length,page->syntax[i]);
    }
    return AMDT_OK;
}

static amdt_status cairo_page_root(const amdt_document *doc,const amdt_cairo_fonts *fonts,
                                    uint32_t width,uint32_t root,uint32_t max_lines,uint32_t max_fragments,
                                    int (*cancel)(void *),void *context,amdt_cairo_page **out)
{
    amdt_cairo_page *page;
    amdt_layout_options options;
#ifdef AMDT_WITH_BIDI_SHAPING
    literal_measure_context literal={0};
#endif
    amdt_hb_run *base=NULL;
    amdt_status status;
    if (!out) return AMDT_INVALID_ARGUMENT;
    *out=NULL;
    if (!doc || !fonts || !fonts->regular || !width) return AMDT_INVALID_ARGUMENT;
    if (width>IMAGE_LIMIT) return AMDT_LIMIT;
    status=amdt_hb_shape(fonts->regular->hb," ",1,AMDT_HB_LTR,&base);
    if (status!=AMDT_OK) return status;
    page=calloc(1,sizeof(*page));
    if (!page) { amdt_hb_run_free(base); return AMDT_OUT_OF_MEMORY; }
    page->doc=doc; page->fonts=*fonts;
    page->padding=root==AMDT_NONE?(width/4<12?width/4:12):0; page->width=width-2*page->padding;
    amdt_layout_options_init(&options);
    options.width=page->width*64u; options.indent=28u*64u; options.block_gap=7u*64u;
    options.min_ascent=base->ascent; options.min_descent=base->descent;
    options.max_fragments=max_fragments; options.max_lines=max_lines;
    options.cancel=cancel; options.cancel_context=context;
    options.table_padding=6u*64u;
    options.code_header_height=28u*64u; options.code_action_width=34u*64u;
    options.measure=measure_span; options.measure_context=&page->fonts;
#ifdef AMDT_WITH_BIDI_SHAPING
    if(root!=AMDT_NONE) {
        page->literal_unicode=1;
        literal.fonts=&page->fonts; options.measure=measure_literal; options.measure_context=&literal;
    }
#endif
#ifdef AMDT_WITH_UNIBREAK
    options.breaks=cjk_breaks; options.break_context=&page->fonts;
#endif
    amdt_hb_run_free(base);
    status=root==AMDT_NONE?amdt_layout_build(doc,&options,&page->layout):
                            amdt_layout_build_literal(doc,root,&options,&page->layout);
#ifdef AMDT_WITH_BIDI_SHAPING
    free(literal.flags);
    if(status==AMDT_INVALID_ARGUMENT && literal.error!=AMDT_OK) status=literal.error;
#endif
    if (status!=AMDT_OK) { amdt_cairo_page_free(page); return status; }
    status=build_syntax(page,root);
    if(status!=AMDT_OK) { amdt_cairo_page_free(page); return status; }
    *out=page;
    return AMDT_OK;
}

amdt_status amdt_cairo_page_build(const amdt_document *doc,const amdt_cairo_fonts *fonts,
                                 uint32_t width,amdt_cairo_page **out)
{
    return cairo_page_root(doc,fonts,width,AMDT_NONE,RENDER_LINE_LIMIT,RENDER_FRAGMENT_LIMIT,NULL,NULL,out);
}

void amdt_cairo_page_free(amdt_cairo_page *page)
{
    if (!page) return;
    if(page->syntax) {
        uint32_t i;
        for(i=0;i<page->syntax_count;++i) free(page->syntax[i]);
        free(page->syntax);
    }
    free(page->ink);
    amdt_layout_free(page->layout);
    free(page);
}

const amdt_layout *amdt_cairo_page_layout(const amdt_cairo_page *page)
{ return page?page->layout:NULL; }
uint32_t amdt_cairo_page_width(const amdt_cairo_page *page)
{
    uint32_t width;
    if(!page) return 0;
    width=(uint32_t)(((uint64_t)amdt_layout_width(page->layout)+63u)/64u);
    return (width>page->width?width:page->width)+2u*page->padding;
}
uint32_t amdt_cairo_page_height(const amdt_cairo_page *page)
{ return page?(uint32_t)(((uint64_t)amdt_layout_height(page->layout)+63u)/64u)+2u*page->padding:0; }

static double px(int64_t coord) { return (double)coord/64.0; }
/* Snap only the baseline at raster time. Fractional baseline placement in
 * Cairo's glyph raster path produced a few crop-dependent edge pixels in
 * table bands. Integer baseline and integer scroll offsets share the same
 * raster phase; advances, bearings and layout remain in 26.6 units. */
static double raster_baseline(const amdt_line *line)
{ return (double)(((uint64_t)line->y+line->ascent+32u)/64u); }


static void set_font(cairo_t *cr,const amdt_cairo_font *font)
{
    cairo_set_font_face(cr,font->face);
    cairo_set_font_size(cr,font->size);
}

/* A Cairo glyph ID must belong to the exact face which shaped it. Position
 * using HB advances/offsets (Y up); Cairo's page coordinates are Y down. */
static void token_color(cairo_t *cr,unsigned char token)
{
    switch(token) {
    case AMDT_TOKEN_KEYWORD: cairo_set_source_rgb(cr,0.42,0.18,0.67); break;
    case AMDT_TOKEN_STRING: cairo_set_source_rgb(cr,0.08,0.39,0.22); break;
    case AMDT_TOKEN_NUMBER: cairo_set_source_rgb(cr,0.63,0.27,0.08); break;
    case AMDT_TOKEN_COMMENT: cairo_set_source_rgb(cr,0.34,0.40,0.45); break;
    case AMDT_TOKEN_DIRECTIVE: cairo_set_source_rgb(cr,0.10,0.35,0.68); break;
    default: cairo_set_source_rgb(cr,0.12,0.15,0.19); break;
    }
}

static amdt_status draw_run(cairo_t *cr,const amdt_cairo_font *font,const amdt_hb_run *run,
                            double x,double baseline,const unsigned char *colors)
{
    cairo_glyph_t *glyphs;
    int64_t pen_x=0,pen_y=0;
    uint32_t i;
    amdt_status status;
    if (run->missing || run->count>INT_MAX) return AMDT_RENDER_ERROR;
    if (!run->count) return AMDT_OK;
    glyphs=cairo_glyph_allocate((int)run->count);
    if (!glyphs) return AMDT_OUT_OF_MEMORY;
    for (i=0;i<run->count;++i) {
        const amdt_hb_glyph *g=&run->glyphs[i];
        glyphs[i].index=g->glyph;
        glyphs[i].x=x+px(pen_x+g->x_offset);
        glyphs[i].y=baseline-px(pen_y+g->y_offset);
        pen_x+=g->x_advance; pen_y+=g->y_advance;
    }
    set_font(cr,font);
    if(!colors) cairo_show_glyphs(cr,glyphs,(int)run->count);
    else {
        i=0;
        while(i<run->count) {
            uint32_t j=i+1;
            unsigned char color=colors[run->glyphs[i].cluster];
            while(j<run->count && colors[run->glyphs[j].cluster]==color) ++j;
            token_color(cr,color);
            cairo_show_glyphs(cr,glyphs+i,(int)(j-i));
            i=j;
        }
    }
    status=cstatus(cairo_status(cr));
    cairo_glyph_free(glyphs);
    return status;
}

/* Shape precisely the fragment used by layout. Tabs and collapsed spaces
 * shape a space; their logical range remains the original semantic byte(s). */
static amdt_status shape_fragment(const amdt_cairo_page *page,const amdt_fragment *f,
                                   shaped_span *span)
{
    const amdt_node *node=amdt_get_node(page->doc,f->node);
    amdt_hb_run *run;
    amdt_view v;
    const char *s;
    size_t n;
    amdt_status status;
    memset(span,0,sizeof(*span));
    if (!node) return AMDT_INVALID_ARGUMENT;
    v=amdt_string(page->doc,node->text);
    if (f->flags&AMDT_FRAGMENT_TAB) {
        if (!v.data || f->offset>=v.length || f->length!=1 || v.data[f->offset]!='\t')
            return AMDT_INVALID_ARGUMENT;
        s=" "; n=1;
    } else if (f->flags&AMDT_FRAGMENT_SPACE) { s=" "; n=1; }
    else {
        if (!v.data || f->offset>v.length || f->length>v.length-f->offset)
            return AMDT_INVALID_ARGUMENT;
        s=v.data+f->offset; n=f->length;
    }
#ifdef AMDT_WITH_BIDI_SHAPING
    if(page->literal_unicode && !(f->flags&(AMDT_FRAGMENT_TAB|AMDT_FRAGMENT_SPACE)))
        status=literal_exact(&page->fonts,f->style,s,n,1,span);
    else
#endif
    status=shape_span(&page->fonts,f->style,s,n,span);
    if (status!=AMDT_OK) return status;
    run=span->run;
    if (
#ifdef AMDT_WITH_BIDI_SHAPING
        (run->direction!=AMDT_HB_LTR && !(page->literal_unicode && run->direction==AMDT_HB_RTL)) ||
#else
        run->direction!=AMDT_HB_LTR ||
#endif
        run->missing ||
        ((f->flags&AMDT_FRAGMENT_TAB)?
            (run->x_advance<=0 || (uint64_t)f->advance>(uint64_t)run->x_advance*AMDT_DEFAULT_TAB_COLUMNS || !f->advance):
            run->x_advance!=f->advance) || run->ascent!=f->ascent || run->descent!=f->descent) {
        span_free(span); return AMDT_RENDER_ERROR;
    }
    return AMDT_OK;
}
static uint32_t logical_end(const amdt_fragment *f)
{ return f->offset+((f->flags&AMDT_FRAGMENT_SPACE)&&!f->length?1:f->length); }

/* Each LTR cluster is indivisible (ligatures and combining marks included).
 * Fall back to the whole measured fragment for exotic negative advances,
 * zero-glyph spans or a cluster map not starting at byte zero. */
static uint32_t cluster_next(const amdt_hb_run *run,uint32_t i,int64_t *advance)
{
    uint32_t j=i;
    *advance=0;
    do { *advance+=run->glyphs[j++].x_advance; }
    while(j<run->count && run->glyphs[j].cluster==run->glyphs[i].cluster);
    return j;
}
static int cluster_geometry(const amdt_fragment *f,const amdt_hb_run *run)
{
    uint32_t i=0;
    if(f->flags&(AMDT_FRAGMENT_SPACE|AMDT_FRAGMENT_TAB) || !run->count ||
       run->glyphs[run->direction==AMDT_HB_RTL?run->count-1:0].cluster!=0) return 0;
    while(i<run->count) {
        int64_t advance;
        i=cluster_next(run,i,&advance);
        if(advance<0) return 0;
    }
    return 1;
}
static void paint_selection(cairo_t *cr,const amdt_line *line,const amdt_fragment *f,
                            const amdt_hb_run *run,const amdt_selection *range)
{
    uint32_t i=0;
    int64_t x=f->x;
    double y=px(line->y),h=px((uint64_t)line->ascent+line->descent);
    if(!amdt_selection_intersects(range,f->node,f->offset,logical_end(f))) return;
    cairo_set_source_rgb(cr,0.73,0.85,0.99);
    if(!cluster_geometry(f,run)) {
        cairo_rectangle(cr,px(x),y,px(f->advance),h); cairo_fill(cr); return;
    }
    /* Merge adjoining selected clusters into one rectangle, avoiding
     * antialiasing seams at fractional advance boundaries. */
    {
        int64_t first=-1,last=0;
        uint32_t logical_right=logical_end(f);
        while(i<run->count) {
            int64_t advance;
            uint32_t j=cluster_next(run,i,&advance);
            uint32_t a=f->offset+run->glyphs[i].cluster;
            uint32_t b=run->direction==AMDT_HB_RTL?logical_right:
                       j<run->count?f->offset+run->glyphs[j].cluster:logical_end(f);
            logical_right=a;
            if(amdt_selection_intersects(range,f->node,a,b)) {
                if(first<0) first=x;
                last=x+advance;
            }
            x+=advance; i=j;
        }
        if(first>=0 && last>first) {
            cairo_rectangle(cr,px(first),y,px(last-first),h); cairo_fill(cr);
        }
    }
}

static amdt_status draw_span(cairo_t *cr,const shaped_span *span,double x,
                             double baseline,const unsigned char *colors)
{
    const amdt_hb_run *run=span->run;
    uint32_t i=0,j,k;
    int64_t pen=0;
    if(!span->faces) return draw_run(cr,span->font,run,x,baseline,colors);
    while(i<run->count) {
        amdt_hb_run part=*run;
        amdt_status status;
        j=i+1;
        while(j<run->count && span->faces[j]==span->faces[i]) ++j;
        part.glyphs=run->glyphs+i; part.count=j-i;
        status=draw_run(cr,span->faces[i],&part,x+px(pen),baseline,colors);
        if(status!=AMDT_OK) return status;
        for(k=i;k<j;++k) pen+=run->glyphs[k].x_advance;
        i=j;
    }
    return AMDT_OK;
}

static amdt_status draw_fragment(cairo_t *cr,const amdt_cairo_page *page,
                                 const amdt_line *line,const amdt_fragment *f,
                                 const amdt_cairo_render_options *options)
{
    shaped_span span={0};
    amdt_status status=shape_fragment(page,f,&span);
    const unsigned char *colors=NULL;
    double x=px(f->x), baseline=raster_baseline(line);
    if(status!=AMDT_OK) return status;
#ifdef AMDT_WITH_BIDI_SHAPING
    if(span.escaped) {
        cairo_set_source_rgb(cr,1.0,0.89,0.70);
        cairo_rectangle(cr,x,px(line->y),px(f->advance),px((uint64_t)line->ascent+line->descent));
        cairo_fill(cr);
    }
#endif
    if(options && options->selection) paint_selection(cr,line,f,span.run,options->selection);
    if((!options || options->syntax_highlight) && page->syntax && f->node>=page->syntax_base &&
       f->node-page->syntax_base<page->syntax_count && page->syntax[f->node-page->syntax_base] &&
       !(f->flags&(AMDT_FRAGMENT_TAB|AMDT_FRAGMENT_SPACE)))
        colors=page->syntax[f->node-page->syntax_base]+f->offset;
    if (f->style.flags&AMDT_STYLE_LINK) cairo_set_source_rgb(cr,0.10,0.30,0.70);
    else cairo_set_source_rgb(cr,0.12,0.15,0.19);
#ifdef AMDT_WITH_BIDI_SHAPING
    if(span.escaped) {
        colors=NULL; cairo_set_source_rgb(cr,0.53,0.16,0.05);
    }
#endif
    status=(f->flags&AMDT_FRAGMENT_TAB)?AMDT_OK:draw_span(cr,&span,x,baseline,colors);
    if(status!=AMDT_OK) { span_free(&span); return status; }
    if (f->style.flags&AMDT_STYLE_LINK) {
        cairo_rectangle(cr,x,baseline+1,px(f->advance),1);
        cairo_fill(cr);
    }
    if (f->style.flags&AMDT_STYLE_STRIKE) {
        cairo_rectangle(cr,x,baseline-span.font->size*0.30,px(f->advance),1);
        cairo_fill(cr);
    }
    span_free(&span);
    return cstatus(cairo_status(cr));
}

static amdt_status draw_marker(cairo_t *cr,const amdt_cairo_page *page,const amdt_line *line)
{
    const amdt_node *item;
    const amdt_cairo_font *font=page->fonts.regular;
    amdt_hb_run *run=NULL;
    amdt_status status;
    char marker[24];
    int len;
    if (line->item==AMDT_NONE) return AMDT_OK;
    item=amdt_get_node(page->doc,line->item);
    if (!item || item->kind!=AMDT_LIST_ITEM) return AMDT_INVALID_ARGUMENT;
    if (item->task==AMDT_TASK_CHECKED) len=snprintf(marker,sizeof(marker),"[x]");
    else if (item->task==AMDT_TASK_OPEN) len=snprintf(marker,sizeof(marker),"[ ]");
    else if (amdt_get_node(page->doc,item->parent)->kind==AMDT_ORDERED_LIST)
        len=snprintf(marker,sizeof(marker),"%lu.",(unsigned long)line->ordinal);
    else len=snprintf(marker,sizeof(marker),"-");
    if (len<0 || (size_t)len>=sizeof(marker)) return AMDT_RENDER_ERROR;
    status=amdt_hb_shape(font->hb,marker,(size_t)len,AMDT_HB_LTR,&run);
    if (status!=AMDT_OK) return status;
    cairo_set_source_rgb(cr,0.27,0.32,0.38);
    status=draw_run(cr,font,run,px(line->x)-px(run->x_advance)-4,
                    raster_baseline(line),NULL);
    amdt_hb_run_free(run);
    return status;
}

/* Header/button hit rectangle is in immutable layout units. Draw a
 * compact overlapping-pages icon inside it; no text/ink overlaps code. */
static amdt_status draw_code_header(cairo_t *cr,const amdt_cairo_page *page,
                                   const amdt_line *line,const amdt_node *block)
{
    double x=px(line->x),y=px(line->y),w=px(line->width);
    double h=px((uint64_t)line->ascent+line->descent),button=px(line->action_width);
    double bx=x+w-button+5,by=y+3;
    amdt_view label=amdt_string(page->doc,block->target);
    const amdt_cairo_font *font=page->fonts.regular;
    amdt_hb_run *run=NULL;
    amdt_status status=AMDT_OK;
    size_t i;
    cairo_set_source_rgb(cr,0.89,0.92,0.95);
    cairo_rectangle(cr,x,y,w,h); cairo_fill(cr);
    cairo_set_source_rgb(cr,0.78,0.82,0.87);
    cairo_rectangle(cr,x,y+h-1,w,1); cairo_fill(cr);

    /* Display a short safe language identifier if it fits. No font fallback
     * or shaping errors are introduced by arbitrary info strings. */
    if(label.length && label.length<=32 && w>button+16) {
        for(i=0;i<label.length;++i) {
            unsigned char c=(unsigned char)label.data[i];
            if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||
                 c=='_'||c=='-'||c=='+'||c=='.'||c=='#')) break;
        }
        if(i==label.length) {
            status=amdt_hb_shape(font->hb,label.data,label.length,AMDT_HB_LTR,&run);
            if(status==AMDT_OK && !run->missing && px(run->x_advance)<=w-button-16 &&
               px((uint64_t)run->ascent+run->descent)<=h-4) {
                double baseline=y+(h-px((uint64_t)run->ascent+run->descent))/2+px(run->ascent);
                cairo_set_source_rgb(cr,0.30,0.36,0.43);
                status=draw_run(cr,font,run,x+8,baseline,NULL);
            }
            amdt_hb_run_free(run);
            if(status!=AMDT_OK) return status;
        }
    }
    /* The full 34x28 action zone includes a 24x22 visible button. */
    cairo_set_source_rgb(cr,0.99,0.99,1);
    cairo_rectangle(cr,bx+0.5,by+0.5,button-11,h-7); cairo_fill_preserve(cr);
    cairo_set_source_rgb(cr,0.66,0.72,0.79);
    cairo_set_line_width(cr,1); cairo_stroke(cr);
    cairo_set_source_rgb(cr,0.27,0.35,0.44);
    cairo_set_line_width(cr,1.35);
    cairo_rectangle(cr,bx+6,by+4,9,11); cairo_stroke(cr);
    cairo_set_source_rgb(cr,0.99,0.99,1);
    cairo_rectangle(cr,bx+10,by+7,9,11); cairo_fill_preserve(cr);
    cairo_set_source_rgb(cr,0.27,0.35,0.44); cairo_stroke(cr);
    return cstatus(cairo_status(cr));
}

static amdt_status draw_line(cairo_t *cr,const amdt_cairo_page *page,const amdt_line *line,
                             const amdt_cairo_render_options *options)
{
    const amdt_node *block=amdt_get_node(page->doc,line->block);
    double x=px(line->x), y=px(line->y),height=px((uint64_t)line->ascent+line->descent);
    uint32_t i;
    amdt_status status;
    if (!block) return AMDT_INVALID_ARGUMENT;
    if (block->kind==AMDT_CODE_BLOCK || block->kind==AMDT_HTML_BLOCK) {
        cairo_set_source_rgb(cr,0.94,0.95,0.96);
        double w=page->width>x?page->width-x:0;
        if (w<px(line->width)) w=px(line->width);
        cairo_rectangle(cr,x,y,w,height);
        cairo_fill(cr);
    }
    if (line->quote_depth) {
        /* Initial quote cue; nested marker allocation is not a full box model. */
        cairo_set_source_rgb(cr,0.64,0.69,0.76);
        cairo_rectangle(cr,x>=14?x-14:0,y,2,height);
        cairo_fill(cr);
    }
    if (block->kind==AMDT_RULE) {
        cairo_set_source_rgb(cr,0.72,0.75,0.80);
        cairo_rectangle(cr,x,y+height/2,page->width>x?page->width-x:0,1);
        cairo_fill(cr);
    }
    status=draw_marker(cr,page,line);
    if (status!=AMDT_OK) return status;
    if(line->flags&AMDT_LINE_CODE_HEADER) return draw_code_header(cr,page,line,block);
    for (i=0;i<line->fragment_count;++i) {
        const amdt_fragment *f=amdt_layout_fragment(page->layout,line->first_fragment+i);
        if (!f) return AMDT_INVALID_ARGUMENT;
        if (f->cell!=AMDT_NONE) {
            const amdt_cell_box *box=amdt_layout_cell(page->layout,f->cell);
            if (!box) return AMDT_INVALID_ARGUMENT;
            cairo_save(cr);
            cairo_rectangle(cr,px(box->x),px(box->y),px(box->width),px(box->height));
            cairo_clip(cr);
            status=draw_fragment(cr,page,line,f,options);
            cairo_restore(cr);
        } else status=draw_fragment(cr,page,line,f,options);
        if (status!=AMDT_OK) return status;
    }
    return cstatus(cairo_status(cr));
}

static void configure_font_options(cairo_font_options_t *options)
{
    cairo_font_options_set_hint_style(options,CAIRO_HINT_STYLE_NONE);
    cairo_font_options_set_hint_metrics(options,CAIRO_HINT_METRICS_OFF);
    cairo_font_options_set_antialias(options,CAIRO_ANTIALIAS_GRAY);
}

/* Record the real drawing operations once, with the same font options and
 * integer translation phase as a viewport. Discard recordings immediately.
 * Extents include markers, glyph overhang, headers and decorations. Union
 * the layout line box to cover selection even when the base ink is empty.
 * Guard against rounding/AA differences and skip index use for extreme
 * geometry or any backend/measurement failure. Never substitute an
 * approximate glyph advance box for unknown ink. */
int amdt_cairo_page_prepare_viewport(amdt_cairo_page *page)
{
#if defined(CAIRO_HAS_RECORDING_SURFACE) && CAIRO_HAS_RECORDING_SURFACE && !defined(AMDT_DISABLE_INK_INDEX)
    ink_extent *ink=NULL;
    cairo_font_options_t *opts=NULL;
    uint32_t i,count;
    int ok=0;
    if(!page) return 0;
    if(page->ink) return 1;
    count=amdt_layout_line_count(page->layout);
    if(count<INK_INDEX_MIN_LINES || count>RENDER_LINE_LIMIT ||
       amdt_cairo_page_width(page)>INK_INDEX_COORD_LIMIT ||
       amdt_cairo_page_height(page)>INK_INDEX_COORD_LIMIT) return 0;
    ink=calloc(count,sizeof(*ink));
    if(!ink) return 0;
    opts=cairo_font_options_create();
    if(cairo_font_options_status(opts)!=CAIRO_STATUS_SUCCESS) goto done;
    configure_font_options(opts);
    for(i=0;i<count;++i) {
        const amdt_line *line=amdt_layout_line(page->layout,i);
        cairo_surface_t *surface=cairo_recording_surface_create(CAIRO_CONTENT_COLOR_ALPHA,NULL);
        cairo_t *cr=NULL;
        double x=0,y=0,w=0,h=0,top,bottom;
        uint32_t origin=line->y/64u;
        amdt_status status=cstatus(cairo_surface_status(surface));
        if(status==AMDT_OK) {
            cr=cairo_create(surface);
            status=cstatus(cairo_status(cr));
        }
        if(status==AMDT_OK) {
            cairo_set_font_options(cr,opts);
            cairo_translate(cr,0,-(double)origin);
            status=draw_line(cr,page,line,NULL);
        }
        if(cr) cairo_destroy(cr);
        if(status==AMDT_OK) {
            cairo_recording_surface_ink_extents(surface,&x,&y,&w,&h);
            status=cstatus(cairo_surface_status(surface));
        }
        cairo_surface_destroy(surface);
        /* The comparisons also reject NaN and infinity before conversion.
         * A margin of four pixels covers rasterization/rounding edges. */
        if(status!=AMDT_OK || !(y>=-(double)INK_INDEX_COORD_LIMIT &&
           y<=(double)INK_INDEX_COORD_LIMIT && h>=0 &&
           h<=2.0*INK_INDEX_COORD_LIMIT && x>=-(double)INK_INDEX_COORD_LIMIT &&
           x<=(double)INK_INDEX_COORD_LIMIT && w>=0 && w<=2.0*INK_INDEX_COORD_LIMIT)) goto done;
        top=px(line->y); bottom=px((uint64_t)line->y+line->ascent+line->descent);
        if(h>0 && w>0) {
            if(y+origin<top) top=y+origin;
            if(y+origin+h>bottom) bottom=y+origin+h;
        }
        ink[i].top=(int32_t)top-INK_GUARD-1;
        ink[i].bottom=(int32_t)bottom+INK_GUARD+1;
        ink[i].prefix_bottom=i && ink[i-1].prefix_bottom>ink[i].bottom?
                             ink[i-1].prefix_bottom:ink[i].bottom;
    }
    for(i=count;i-->0;) {
        ink[i].suffix_top=i+1<count && ink[i+1].suffix_top<ink[i].top?
                          ink[i+1].suffix_top:ink[i].top;
    }
    page->ink=ink; ink=NULL; ok=1;
done:
    if(opts) cairo_font_options_destroy(opts);
    free(ink);
    return ok;
#else
    (void)page;
    return 0;
#endif
}

/* Prefix maxima / suffix minima are monotone even for overlapping or
 * out-of-order ink bounds. Limit traversal to a contiguous range, then
 * filter individual extents, preserving original painter order. */
static uint32_t ink_begin(const ink_extent *ink,uint32_t count,int64_t y)
{
    uint32_t lo=0,hi=count;
    while(lo<hi) {
        uint32_t mid=lo+(hi-lo)/2;
        if(ink[mid].prefix_bottom<=y) lo=mid+1; else hi=mid;
    }
    return lo;
}
static uint32_t ink_end(const ink_extent *ink,uint32_t count,int64_t y)
{
    uint32_t lo=0,hi=count;
    while(lo<hi) {
        uint32_t mid=lo+(hi-lo)/2;
        if(ink[mid].suffix_top<y) lo=mid+1; else hi=mid;
    }
    return lo;
}

amdt_status amdt_cairo_render_profiled(const amdt_cairo_page *page,uint32_t width,uint32_t height,
                                      uint32_t scroll_x,uint32_t scroll_y,
                                      const amdt_cairo_render_options *render_options,int reference,
                                      amdt_cairo_render_stats *stats,amdt_cairo_bitmap **out)
{
    amdt_cairo_bitmap *b=NULL;
    cairo_t *cr=NULL;
    cairo_font_options_t *options=NULL;
    amdt_status status;
    uint32_t i,begin=0,end;
    int indexed;
    int64_t top,bottom;
    amdt_cairo_render_stats local;
    if(!stats) stats=&local;
    memset(stats,0,sizeof(*stats));
    if (!out) return AMDT_INVALID_ARGUMENT;
    *out=NULL;
    if (!page || !width || !height || (render_options && render_options->selection &&
        !amdt_selection_valid(page->doc,render_options->selection))) return AMDT_INVALID_ARGUMENT;
    if (width>IMAGE_LIMIT || height>IMAGE_LIMIT ||
        scroll_x>0x3fffffffu/64u || scroll_y>0x3fffffffu/64u) return AMDT_LIMIT;
    stats->lines_total=amdt_layout_line_count(page->layout);
    stats->fragments_total=amdt_layout_fragment_count(page->layout);
    stats->cells_total=amdt_layout_cell_count(page->layout);
    indexed=page->ink && !reference;
    stats->indexed=indexed;
    top=(int64_t)scroll_y-page->padding;
    bottom=top+height;
    end=stats->lines_total;
    if(indexed) {
        begin=ink_begin(page->ink,end,top);
        end=ink_end(page->ink,end,bottom);
    }
    b=calloc(1,sizeof(*b));
    if (!b) return AMDT_OUT_OF_MEMORY;
    b->width=width; b->height=height;
    b->surface=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,(int)width,(int)height);
    status=cstatus(cairo_surface_status(b->surface));
    if (status!=AMDT_OK) goto done;
    cr=cairo_create(b->surface);
    status=cstatus(cairo_status(cr));
    if (status!=AMDT_OK) goto done;
    options=cairo_font_options_create();
    status=cstatus(cairo_font_options_status(options));
    if (status!=AMDT_OK) goto done;
    configure_font_options(options);
    cairo_set_font_options(cr,options);
    cairo_set_source_rgb(cr,1,1,1);
    cairo_paint(cr);
    cairo_rectangle(cr,0,0,width,height);
    cairo_clip(cr);
    cairo_translate(cr,(double)page->padding-scroll_x,(double)page->padding-scroll_y);
    /* Table boxes are drawn before text so adjacent cell backgrounds cannot
     * erase glyphs. Grid stays inside each box, including at viewport edges. */
    for (i=0;i<amdt_layout_cell_count(page->layout);++i) {
        const amdt_cell_box *box=amdt_layout_cell(page->layout,i);
        double x=px(box->x),y=px(box->y),w=px(box->width),h=px(box->height);
        if(indexed && (y+h+INK_GUARD<=top || y-INK_GUARD>=bottom)) continue;
        ++stats->cells_drawn;
        if (box->flags&AMDT_CELL_HEADER) cairo_set_source_rgb(cr,0.90,0.93,0.96);
        else cairo_set_source_rgb(cr,0.99,0.99,0.99);
        cairo_rectangle(cr,x,y,w,h); cairo_fill(cr);
        cairo_set_source_rgb(cr,0.77,0.80,0.84);
        /* A half-pixel inset gives a one-pixel border in the normal profile. */
        if (w>1 && h>1) {
            cairo_set_line_width(cr,1);
            cairo_rectangle(cr,x+0.5,y+0.5,w-1,h-1); cairo_stroke(cr);
        }
    }
    /* Reference path draws every line. Indexed path only excludes lines
     * whose conservative recorded ink and selection box miss the viewport. */
    for (i=begin;i<end;++i) {
        const amdt_line *line;
        ++stats->lines_examined;
        if(indexed && (page->ink[i].bottom<=top || page->ink[i].top>=bottom)) continue;
        line=amdt_layout_line(page->layout,i);
        ++stats->lines_drawn; stats->fragments_drawn+=line->fragment_count;
        status=draw_line(cr,page,line,render_options);
        if (status!=AMDT_OK) goto done;
    }
    status=cstatus(cairo_status(cr));
    cairo_surface_flush(b->surface);
    if (status==AMDT_OK) status=cstatus(cairo_surface_status(b->surface));
    if (status==AMDT_OK) { *out=b; b=NULL; }
done:
    if (options) cairo_font_options_destroy(options);
    if (cr) cairo_destroy(cr);
    amdt_cairo_bitmap_free(b);
    return status;
}

amdt_status amdt_cairo_render_ex(const amdt_cairo_page *page,uint32_t width,uint32_t height,
                                uint32_t scroll_x,uint32_t scroll_y,
                                const amdt_cairo_render_options *options,amdt_cairo_bitmap **out)
{ return amdt_cairo_render_profiled(page,width,height,scroll_x,scroll_y,options,0,NULL,out); }

amdt_status amdt_cairo_render(const amdt_cairo_page *page,uint32_t width,uint32_t height,
                             uint32_t scroll_x,uint32_t scroll_y,amdt_cairo_bitmap **out)
{ return amdt_cairo_render_ex(page,width,height,scroll_x,scroll_y,NULL,out); }

static uint64_t distance(int64_t p,int64_t a,int64_t b)
{ return p<a?(uint64_t)(a-p):p>b?(uint64_t)(p-b):0; }

amdt_status amdt_cairo_caret_at(const amdt_cairo_page *page,int32_t x,int32_t y,
                               uint32_t scroll_x,uint32_t scroll_y,amdt_caret *out)
{
    const amdt_line *line=NULL;
    const amdt_fragment *f=NULL;
    shaped_span span={0};
    amdt_hb_run *run=NULL;
    uint64_t best=UINT64_MAX;
    int64_t px_x,px_y,pen;
    uint32_t i;
    amdt_status status;
    if(!out) return AMDT_INVALID_ARGUMENT;
    out->node=AMDT_NONE; out->offset=0;
    if(!page) return AMDT_INVALID_ARGUMENT;
    if(scroll_x>0x3fffffffu/64u || scroll_y>0x3fffffffu/64u) return AMDT_LIMIT;
    px_x=((int64_t)x+scroll_x-page->padding)*64;
    px_y=((int64_t)y+scroll_y-page->padding)*64;
    /* Nearest nonempty line and then nearest advance box, including gaps,
     * padded cells, margin clicks and drag beyond the viewport. */
    for(i=0;i<amdt_layout_line_count(page->layout);++i) {
        const amdt_line *l=amdt_layout_line(page->layout,i);
        uint64_t d=distance(px_y,l->y,(int64_t)l->y+l->ascent+l->descent-1);
        if(l->fragment_count && d<best) { best=d; line=l; if(!d) break; }
    }
    if(!line) return AMDT_INVALID_ARGUMENT;
    best=UINT64_MAX;
    for(i=0;i<line->fragment_count;++i) {
        const amdt_fragment *p=amdt_layout_fragment(page->layout,line->first_fragment+i);
        uint64_t d=distance(px_x,p->x,(int64_t)p->x+p->advance);
        if(d<best) { best=d; f=p; if(!d) break; }
    }
    if(!f) return AMDT_INVALID_ARGUMENT;
    out->node=f->node;
    if(px_x<=f->x) { out->offset=f->offset; return AMDT_OK; }
    if(px_x>=(int64_t)f->x+f->advance) { out->offset=logical_end(f); return AMDT_OK; }
    status=shape_fragment(page,f,&span);
    if(status!=AMDT_OK) { out->node=AMDT_NONE; return status; }
    run=span.run;
    if(!cluster_geometry(f,run))
        out->offset=(px_x-f->x)*2<f->advance?f->offset:logical_end(f);
    else {
        pen=f->x; i=0; out->offset=logical_end(f);
        while(i<run->count) {
            int64_t advance;
            uint32_t j=cluster_next(run,i,&advance);
            if(px_x<=pen+advance) {
                out->offset=(px_x-pen)*2<advance?f->offset+run->glyphs[i].cluster:
                    (j<run->count?f->offset+run->glyphs[j].cluster:logical_end(f));
                break;
            }
            pen+=advance; i=j;
        }
    }
    span_free(&span);
    return AMDT_OK;
}

amdt_status amdt_cairo_action_at(const amdt_cairo_page *page,uint32_t width,uint32_t height,
                                int32_t x,int32_t y,uint32_t scroll_x,uint32_t scroll_y,
                                amdt_action *out)
{
    int64_t dx,dy;
    if(!out) return AMDT_INVALID_ARGUMENT;
    *out=amdt_action_for_node(NULL,AMDT_NONE);
    if(!page || !width || !height) return AMDT_INVALID_ARGUMENT;
    if(width>IMAGE_LIMIT || height>IMAGE_LIMIT ||
       scroll_x>0x3fffffffu/64u || scroll_y>0x3fffffffu/64u) return AMDT_LIMIT;
    if(x<0 || y<0 || (uint32_t)x>=width || (uint32_t)y>=height) return AMDT_OK;
    dx=((int64_t)x+scroll_x-page->padding)*64;
    dy=((int64_t)y+scroll_y-page->padding)*64;
    if(dx<0 || dy<0 || dx>0x3fffffffu || dy>0x3fffffffu) return AMDT_OK;
    *out=amdt_action_at(page->layout,(uint32_t)dx,(uint32_t)dy);
    return AMDT_OK;
}

int amdt_cairo_anchor_scroll(const amdt_cairo_page *page,const amdt_navigation *nav,uint32_t *y)
{
    uint32_t logical;
    if(!page || !y || !amdt_action_anchor_y(page->layout,nav,&logical)) return 0;
    *y=nav->anchor?logical/64u+page->padding:0u; return 1;
}

void amdt_cairo_bitmap_free(amdt_cairo_bitmap *b)
{
    if (!b) return;
    if (b->surface) cairo_surface_destroy(b->surface);
    free(b);
}
uint32_t amdt_cairo_bitmap_width(const amdt_cairo_bitmap *b) { return b?b->width:0; }
uint32_t amdt_cairo_bitmap_height(const amdt_cairo_bitmap *b) { return b?b->height:0; }

const unsigned char *amdt_cairo_bitmap_data(const amdt_cairo_bitmap *b,size_t *stride)
{
    if (stride) *stride=0;
    if (!b) return NULL;
    if (stride) *stride=(size_t)cairo_image_surface_get_stride(b->surface);
    return cairo_image_surface_get_data(b->surface);
}

amdt_status amdt_cairo_bitmap_pixel(const amdt_cairo_bitmap *b,uint32_t x,uint32_t y,
                                   uint32_t *argb)
{
    size_t stride;
    const unsigned char *data;
    if (!b || !argb || x>=b->width || y>=b->height) return AMDT_INVALID_ARGUMENT;
    data=amdt_cairo_bitmap_data(b,&stride);
    if (!data || stride<(size_t)b->width*4u) return AMDT_RENDER_ERROR;
    memcpy(argb,data+(size_t)y*stride+(size_t)x*4u,4);
    return AMDT_OK;
}

amdt_status amdt_cairo_bitmap_png(const amdt_cairo_bitmap *b,const char *path)
{
    if (!b || !path) return AMDT_INVALID_ARGUMENT;
#if CAIRO_HAS_PNG_FUNCTIONS
    return cstatus(cairo_surface_write_to_png(b->surface,path));
#else
    return AMDT_RENDER_ERROR;
#endif
}

#ifdef AMDT_WITH_BIDI_SHAPING
static const amdt_hb_font *bidi_face(void *context,amdt_style style,uint32_t candidate,
                                     const void **cookie)
{
    const amdt_cairo_fonts *fonts=context;
    const amdt_cairo_font *primary=select_font(fonts,style);
    const amdt_cairo_font *f=candidate>AMDT_CAIRO_FALLBACK_LIMIT?NULL:
                             candidate?fallback_font(fonts,style,candidate-1):primary;
    *cookie=f;
    return f?f->hb:NULL;
}
/* Only the rows between top and bottom, which are made for this call. */
static amdt_status draw_picture(cairo_t *cr,const amdt_pictures *pictures,uint32_t image,
                                double x,double y,uint32_t width,uint32_t height,double top,double bottom)
{
    uint32_t first=0,rows=height,i;
    cairo_surface_t *surface;
    amdt_status status;
    if(y+height<=top || y>=bottom) return AMDT_OK;
    if(y<top) first=(uint32_t)(top-y);
    if(y+height>bottom) rows=(uint32_t)(bottom-y)+1u;
    if(rows>height) rows=height;
    rows-=first;
    surface=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,(int)width,(int)rows);
    status=cstatus(cairo_surface_status(surface));
    if(status==AMDT_OK) {
        unsigned char *data=cairo_image_surface_get_data(surface);
        size_t stride=(size_t)cairo_image_surface_get_stride(surface);
        for(i=0;i<rows;i++) pictures->row(pictures->context,image,width,height,first+i,(uint32_t *)(void *)(data+i*stride));
        cairo_surface_mark_dirty(surface);
        cairo_set_source_surface(cr,surface,x,y+first);
        cairo_rectangle(cr,x,y+first,width,rows); cairo_fill(cr);
        status=cstatus(cairo_status(cr));
        cairo_set_source_rgb(cr,0,0,0); /* lets go of the surface */
    }
    cairo_surface_destroy(surface); return status;
}
/* An alternative text shows that it stands for a picture. */
static void draw_frame(cairo_t *cr,double x,double y,double w,double h)
{
    cairo_set_source_rgb(cr,0.64,0.69,0.76);
    cairo_rectangle(cr,x,y,w,1); cairo_rectangle(cr,x,y+h-1,w,1);
    cairo_rectangle(cr,x,y+1,1,h-2); cairo_rectangle(cr,x+w-1,y+1,1,h-2);
    cairo_fill(cr);
}
static amdt_status draw_bidi_plan(cairo_t *cr,const amdt_bidi_shaped_line *line,double origin_x,double baseline,
                                  const amdt_pictures *pictures,double top,double bottom)
{
    uint32_t i,j,n=amdt_bidi_shaped_count(line);
    for(i=0;i<n;i=j) {
        const amdt_bidi_shaped_item *first=amdt_bidi_shaped_get(line,i),*item=first;
        uint32_t ascent=0,descent=0;
        double left,right;
        for(j=i;j<n && (item=amdt_bidi_shaped_get(line,j))->image==first->image;j++) {
            if(item->run->ascent>ascent) ascent=item->run->ascent;
            if(item->run->descent>descent) descent=item->run->descent;
        }
        if(first->image==AMDT_NONE || first->substitute==AMDT_SHAPED_PICTURE) continue;
        item=amdt_bidi_shaped_get(line,j-1);
        left=floor(origin_x+px(first->x))-2; right=ceil(origin_x+px(item->x)+px(item->run->x_advance))+2;
        ascent=(ascent+63u)/64u; descent=(descent+63u)/64u;
        draw_frame(cr,left,baseline-ascent,right-left,ascent+descent);
    }
    for(i=0;i<n;i++) {
        const amdt_bidi_shaped_item *item=amdt_bidi_shaped_get(line,i);
        const amdt_cairo_font *f=item->face_cookie;
        double x=origin_x+px(item->x);
        amdt_status status;
        if(item->substitute==AMDT_SHAPED_PICTURE) {
            uint32_t width=(uint32_t)(item->run->x_advance/64),height=item->run->ascent/64u;
            if(!pictures) return AMDT_INVALID_ARGUMENT;
            status=draw_picture(cr,pictures,item->image,floor(x+0.5),baseline-height,width,height,top,bottom);
            if(status!=AMDT_OK) return status;
            continue;
        }
        if(item->style.flags&AMDT_STYLE_LINK) cairo_set_source_rgb(cr,0.10,0.30,0.70);
        else if(item->substitute) cairo_set_source_rgb(cr,0.55,0.59,0.64);
        else cairo_set_source_rgb(cr,0.12,0.15,0.19);
        status=draw_run(cr,f,item->run,x,baseline,NULL);
        if(status!=AMDT_OK) return status;
        if(item->style.flags&AMDT_STYLE_LINK) {
            cairo_rectangle(cr,x,baseline+1,px(item->run->x_advance),1); cairo_fill(cr);
        }
        if(item->style.flags&AMDT_STYLE_STRIKE) {
            cairo_rectangle(cr,x,baseline-f->size*0.30,px(item->run->x_advance),1); cairo_fill(cr);
        }
    }
    return cstatus(cairo_status(cr));
}
amdt_status amdt_cairo_render_bidi_line(const amdt_bidi_shape_analysis *a,uint32_t paragraph,
                                       uint32_t offset,uint32_t length,const amdt_cairo_fonts *fonts,
                                       uint32_t width,uint32_t height,amdt_cairo_bitmap **out)
{
    amdt_cairo_fonts portfolio;
    amdt_bidi_shape_fonts shaping;
    amdt_bidi_shaped_line *line=NULL;
    amdt_cairo_bitmap *b=NULL;
    cairo_t *cr=NULL;
    cairo_font_options_t *options=NULL;
    amdt_status status;
    double baseline;
    if(!out) return AMDT_INVALID_ARGUMENT;
    *out=NULL;
    if(!a || !fonts || !fonts->regular || !width || !height) return AMDT_INVALID_ARGUMENT;
    if(width>IMAGE_LIMIT || height>IMAGE_LIMIT) return AMDT_LIMIT;
    portfolio=*fonts; shaping=(amdt_bidi_shape_fonts){&portfolio,bidi_face,NULL,0};
    status=amdt_bidi_shape_line(a,paragraph,offset,length,&shaping,&line);
    if(status!=AMDT_OK) return status;
    status=AMDT_OUT_OF_MEMORY;
    b=calloc(1,sizeof(*b));
    if(!b) goto done;
    b->width=width; b->height=height;
    b->surface=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,(int)width,(int)height);
    status=cstatus(cairo_surface_status(b->surface));
    if(status!=AMDT_OK) goto done;
    cr=cairo_create(b->surface);
    status=cstatus(cairo_status(cr));
    if(status!=AMDT_OK) goto done;
    options=cairo_font_options_create();
    status=cstatus(cairo_font_options_status(options));
    if(status!=AMDT_OK) goto done;
    configure_font_options(options);
    cairo_set_font_options(cr,options);
    cairo_set_source_rgb(cr,1,1,1); cairo_paint(cr);
    baseline=12.0+(double)(((uint64_t)amdt_bidi_shaped_ascent(line)+32u)/64u);
    status=draw_bidi_plan(cr,line,12.0,baseline,NULL,0,height);
    if(status!=AMDT_OK) goto done;
    status=cstatus(cairo_status(cr));
    cairo_surface_flush(b->surface);
    if(status==AMDT_OK) status=cstatus(cairo_surface_status(b->surface));
    if(status==AMDT_OK) { *out=b; b=NULL; }
done:
    if(options) cairo_font_options_destroy(options);
    if(cr) cairo_destroy(cr);
    amdt_cairo_bitmap_free(b); amdt_bidi_shaped_line_free(line);
    return status;
}
/* How far ink may lie from a line: the portfolio's glyphs, moved by their own
 * offsets. Painting skips only lines farther than that from the view. */
static uint32_t portfolio_reach(const amdt_cairo_fonts *fonts)
{
    const amdt_cairo_font *all[]={fonts->regular,fonts->bold,fonts->italic,fonts->bold_italic,fonts->mono};
    uint32_t i,reach=0;
    for(i=0;i<sizeof(all)/sizeof(all[0]);i++) if(all[i] && all[i]->reach>reach) reach=all[i]->reach;
    for(i=0;i<6;i++) if(fonts->headings[i] && fonts->headings[i]->reach>reach) reach=fonts->headings[i]->reach;
    for(i=0;i<AMDT_CAIRO_FALLBACK_LIMIT;i++) {
        if(fonts->fallbacks[i] && fonts->fallbacks[i]->reach>reach) reach=fonts->fallbacks[i]->reach;
        if(fonts->fallback_families[i]) {
            uint32_t r=portfolio_reach(fonts->fallback_families[i]);
            if(r>reach) reach=r;
        }
    }
    return reach+2u;
}
uint32_t amdt_bidi_fonts_reach(const amdt_cairo_fonts *fonts) { return portfolio_reach(fonts); }
struct amdt_cairo_bidi_scope {
    amdt_bidi_wrapped *wrapped;
    amdt_bidi_geometry *geometry;
    uint32_t width,inset,reach;
    const amdt_pictures *pictures;
    amdt_cairo_bidi_scope_stats stats;
};
void amdt_cairo_bidi_scope_free(amdt_cairo_bidi_scope *s)
{
    if(s) { amdt_bidi_geometry_free(s->geometry); amdt_bidi_wrap_free(s->wrapped); free(s); }
}
const amdt_bidi_geometry *amdt_cairo_bidi_scope_geometry(const amdt_cairo_bidi_scope *s)
{ return s?s->geometry:NULL; }
amdt_cairo_bidi_scope_stats amdt_cairo_bidi_scope_statistics(const amdt_cairo_bidi_scope *s)
{ amdt_cairo_bidi_scope_stats z={0}; return s?s->stats:z; }
amdt_status amdt_bidi_scope_geometry(amdt_cairo_bidi_scope *s,const amdt_display *display)
{ return s->geometry?AMDT_OK:amdt_bidi_geometry_build(s->wrapped,display,&s->geometry); }
static amdt_status scope_build(const amdt_bidi_shape_analysis *a,
                                       const amdt_cairo_fonts *fonts,uint32_t width,
                                       const amdt_bidi_wrap_options *fit_options,
                                       uint32_t inset,int geometry,amdt_cairo_bidi_scope **out)
{
    amdt_cairo_fonts portfolio;
    amdt_bidi_shape_fonts shaping;
    amdt_bidi_wrap_options fit;
    amdt_cairo_bidi_scope *s=NULL;
    uint32_t i;
    amdt_status status;
    if(!out) return AMDT_INVALID_ARGUMENT;
    *out=NULL;
    if(!a || !fonts || !fonts->regular || !width) return AMDT_INVALID_ARGUMENT;
    if(width>AMDT_BIDI_EXTENT_LIMIT) return AMDT_LIMIT;
    s=calloc(1,sizeof(*s));
    if(!s) return AMDT_OUT_OF_MEMORY;
    s->width=width; s->inset=inset; s->reach=portfolio_reach(fonts);
    amdt_bidi_wrap_options_init(&fit);
    if(fit_options) fit=*fit_options;
    fit.width=(width-2u*s->inset)*64u;
    portfolio=*fonts; shaping=(amdt_bidi_shape_fonts){&portfolio,bidi_face,fit.pictures,fit.width};
    s->pictures=fit.pictures;
    status=amdt_bidi_wrap_build(a,&shaping,&fit,&s->wrapped);
    if(status==AMDT_OK && geometry) status=amdt_bidi_scope_geometry(s,amdt_bidi_shape_display(a));
    if(status!=AMDT_OK) { amdt_cairo_bidi_scope_free(s); return status; }
    s->reach+=amdt_bidi_wrap_moved(s->wrapped);
    s->stats.lines=amdt_bidi_wrap_count(s->wrapped);
    s->stats.content_width=amdt_bidi_wrap_width(s->wrapped);
    s->stats.content_height=amdt_bidi_wrap_height(s->wrapped);
    for(i=0;i<s->stats.lines;i++)
    {
        const amdt_bidi_wrapped_line *line=amdt_bidi_wrap_get(s->wrapped,i);
        uint32_t j,k,far=0;
        if(line->flags&AMDT_WRAP_OVERFLOW) s->stats.overflow++;
        for(j=0;j<amdt_bidi_shaped_count(line->shaped);j++) {
            const amdt_hb_run *run=amdt_bidi_shaped_get(line->shaped,j)->run;
            for(k=0;k<run->count;k++) {
                int64_t dx=run->glyphs[k].x_offset,dy=run->glyphs[k].y_offset;
                if(dx<0) dx=-dx;
                if(dy<0) dy=-dy;
                if(dx/64>far) far=(uint32_t)(dx/64);
                if(dy/64>far) far=(uint32_t)(dy/64);
            }
        }
        if(portfolio_reach(fonts)+far+1u>s->reach) s->reach=portfolio_reach(fonts)+far+1u;
    }
    *out=s; return AMDT_OK;
}
amdt_status amdt_cairo_bidi_scope_build(const amdt_bidi_shape_analysis *a,
                                       const amdt_cairo_fonts *fonts,uint32_t width,
                                       const amdt_bidi_wrap_options *fit_options,
                                       amdt_cairo_bidi_scope **out)
{
    if(width>IMAGE_LIMIT) { if(out) *out=NULL; return AMDT_LIMIT; }
    return scope_build(a,fonts,width,fit_options,width/4u<12u?width/4u:12u,1,out);
}
amdt_status amdt_bidi_scope_build_content(const amdt_bidi_shape_analysis *a,
                                         const amdt_cairo_fonts *fonts,uint32_t width,
                                         const amdt_bidi_wrap_options *fit_options,
                                         amdt_cairo_bidi_scope **out)
{
    return scope_build(a,fonts,width,fit_options,0,0,out);
}
int amdt_bidi_scope_shaped(const amdt_cairo_bidi_scope *s) { return amdt_bidi_wrap_shaped(s->wrapped); }
uint32_t amdt_bidi_scope_reach(const amdt_cairo_bidi_scope *s) { return s->reach; }
int amdt_bidi_scope_soft(const amdt_cairo_bidi_scope *s)
{
    uint32_t i;
    for(i=0;i<s->stats.lines;i++) if(amdt_bidi_wrap_get(s->wrapped,i)->flags&AMDT_WRAP_SOFT) return 1;
    return 0;
}
amdt_bidi_wrap_stats amdt_bidi_scope_work(const amdt_cairo_bidi_scope *s)
{ return amdt_bidi_wrap_statistics(s?s->wrapped:NULL); }
amdt_status amdt_cairo_bidi_scope_caret_at(const amdt_cairo_bidi_scope *s,int32_t x,int32_t y,
                                           amdt_bidi_visual_position *out)
{
    if(!s) return AMDT_INVALID_ARGUMENT;
    return amdt_bidi_geometry_caret_at(s->geometry,((int64_t)x-s->inset)*64,
                                       ((int64_t)y-s->inset)*64,out);
}
uint32_t amdt_cairo_bidi_scope_link_at(const amdt_cairo_bidi_scope *s,uint32_t height,
                                      int32_t x,int32_t y)
{
    if(!s || !height || height>IMAGE_LIMIT || x<0 || y<0 || (uint32_t)x>=s->width ||
       (uint32_t)y>=height) return AMDT_NONE;
    return amdt_bidi_geometry_link_at(s->geometry,((int64_t)x-s->inset)*64,
                                     ((int64_t)y-s->inset)*64);
}
/* What is selected shows through a picture too. */
static void mark_pictures(cairo_t *cr,const amdt_bidi_wrapped_line *line,double x,double baseline,
                          const amdt_bidi_selection_rect *rects,uint32_t count,double origin_x,double origin_y)
{
    uint32_t i,j;
    for(i=0;i<amdt_bidi_shaped_count(line->shaped);i++) {
        const amdt_bidi_shaped_item *item=amdt_bidi_shaped_get(line->shaped,i);
        double height=item->run->ascent/64u;
        if(item->substitute!=AMDT_SHAPED_PICTURE) continue;
        cairo_save(cr);
        cairo_rectangle(cr,floor(x+px(item->x)+0.5),baseline-height,px(item->run->x_advance),height); cairo_clip(cr);
        cairo_set_source_rgba(cr,0.18,0.42,0.80,0.45);
        for(j=0;j<count;j++) if(rects[j].y==line->y)
            cairo_rectangle(cr,origin_x+px(rects[j].x),origin_y+px(rects[j].y),px(rects[j].width),px(rects[j].height));
        cairo_fill(cr); cairo_restore(cr);
    }
}
amdt_status amdt_bidi_scope_paint(const amdt_cairo_bidi_scope *s,cairo_t *cr,
                                  double origin_x,double origin_y,double top,double bottom,
                                  const amdt_cairo_bidi_scope_render_options *render)
{
    amdt_bidi_selection_rect *rects=NULL;
    const amdt_bidi_visual_stop *caret=NULL;
    uint32_t i,count=0;
    amdt_status status;
    if(!s || !cr || (!s->geometry && render && (render->selection || render->caret))) return AMDT_INVALID_ARGUMENT;
    if(render && render->selection) {
        status=amdt_bidi_geometry_rects(s->geometry,*render->selection,NULL,0,&count);
        if(status!=AMDT_OK) return status;
        if(count) {
            rects=malloc((size_t)count*sizeof(*rects));
            if(!rects) return AMDT_OUT_OF_MEMORY;
            status=amdt_bidi_geometry_rects(s->geometry,*render->selection,rects,count,&count);
            if(status!=AMDT_OK) goto done;
        }
    }
    if(render && render->caret) {
        amdt_caret semantic;
        status=amdt_bidi_geometry_semantic(s->geometry,*render->caret,&semantic);
        if(status!=AMDT_OK) goto done;
        caret=amdt_bidi_geometry_stop(s->geometry,render->caret->stop);
    }
    cairo_set_source_rgb(cr,0.73,0.85,0.99);
    for(i=0;i<count;i++) {
        const amdt_bidi_selection_rect *r=&rects[i];
        if(origin_y+px(r->y)>bottom || origin_y+px((uint64_t)r->y+r->height)<top) continue;
        cairo_rectangle(cr,origin_x+px(r->x),origin_y+px(r->y),px(r->width),px(r->height));
        cairo_fill(cr);
    }
    for(i=0;i<s->stats.lines;i++) {
        const amdt_bidi_wrapped_line *line=amdt_bidi_wrap_get(s->wrapped,i);
        double x=(double)origin_x+px(amdt_bidi_wrap_origin(s->wrapped,i));
        double baseline=(double)origin_y+(double)(((uint64_t)line->y+line->ascent+32u)/64u);
        if(!line->shaped || baseline+s->reach<top) continue;
        if((double)origin_y+px(line->y)-s->reach>bottom) break;
        status=draw_bidi_plan(cr,line->shaped,x,baseline,s->pictures,top,bottom);
        if(status!=AMDT_OK) goto done;
        if(count && s->pictures) mark_pictures(cr,line,x,baseline,rects,count,origin_x,origin_y);
    }
    if(caret) {
        const amdt_bidi_visual_line *line=amdt_bidi_geometry_line(s->geometry,caret->line);
        cairo_set_source_rgb(cr,0.12,0.15,0.19);
        cairo_rectangle(cr,origin_x+px(caret->x),origin_y+px(line->y),1,px(line->height));
        cairo_fill(cr);
    }
    status=cstatus(cairo_status(cr));
done:
    free(rects); return status;
}
amdt_status amdt_bidi_canvas_create(uint32_t width,uint32_t height,
                                    amdt_cairo_bitmap **out,cairo_t **context)
{
    amdt_cairo_bitmap *b=NULL;
    cairo_t *cr=NULL;
    cairo_font_options_t *options=NULL;
    amdt_status status=AMDT_OUT_OF_MEMORY;
    *out=NULL; *context=NULL;
    if(!width || !height) return AMDT_INVALID_ARGUMENT;
    if(width>IMAGE_LIMIT || height>IMAGE_LIMIT) return AMDT_LIMIT;
    b=calloc(1,sizeof(*b));
    if(!b) goto done;
    b->width=width; b->height=height;
    b->surface=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,(int)width,(int)height);
    status=cstatus(cairo_surface_status(b->surface));
    if(status!=AMDT_OK) goto done;
    cr=cairo_create(b->surface);
    status=cstatus(cairo_status(cr));
    if(status!=AMDT_OK) goto done;
    options=cairo_font_options_create();
    status=cstatus(cairo_font_options_status(options));
    if(status!=AMDT_OK) goto done;
    configure_font_options(options); cairo_set_font_options(cr,options);
    cairo_set_source_rgb(cr,1,1,1); cairo_paint(cr);
    status=cstatus(cairo_status(cr));
    if(status==AMDT_OK) { *out=b; *context=cr; b=NULL; cr=NULL; }
done:
    if(options) cairo_font_options_destroy(options);
    if(cr) cairo_destroy(cr);
    amdt_cairo_bitmap_free(b); return status;
}
amdt_status amdt_bidi_canvas_finish(cairo_t *cr)
{
    amdt_status status=cstatus(cairo_status(cr));
    cairo_surface_t *surface=cairo_get_target(cr);
    cairo_surface_flush(surface);
    if(status==AMDT_OK) status=cstatus(cairo_surface_status(surface));
    cairo_destroy(cr); return status;
}
amdt_status amdt_bidi_label(const amdt_cairo_font *font,const char *label,cairo_t *cr,
                            double right,double top,uint32_t *width,uint32_t *height)
{
    amdt_hb_run *run=NULL;
    amdt_status status=amdt_hb_shape(font->hb,label,strlen(label),AMDT_HB_LTR,&run);
    if(status!=AMDT_OK) return status;
    if(run->missing || run->x_advance<0) status=AMDT_RENDER_ERROR;
    else {
        *width=(uint32_t)(((uint64_t)run->x_advance+63)/64);
        *height=(uint32_t)(((uint64_t)run->ascent+run->descent+63)/64);
        if(cr) {
            cairo_set_source_rgb(cr,0.27,0.32,0.38);
            status=draw_run(cr,font,run,right-px(run->x_advance),
                            top+(double)(((uint64_t)run->ascent+32u)/64u),NULL);
        }
    }
    amdt_hb_run_free(run); return status;
}
amdt_status amdt_cairo_bidi_scope_render(const amdt_cairo_bidi_scope *s,uint32_t height,
                                         const amdt_cairo_bidi_scope_render_options *render,
                                         amdt_cairo_bitmap **out)
{
    amdt_cairo_bitmap *b=NULL;
    cairo_t *cr=NULL;
    amdt_status status,finish;
    if(!out) return AMDT_INVALID_ARGUMENT;
    *out=NULL;
    if(!s) return AMDT_INVALID_ARGUMENT;
    status=amdt_bidi_canvas_create(s->width,height,&b,&cr);
    if(status!=AMDT_OK) return status;
    status=amdt_bidi_scope_paint(s,cr,s->inset,s->inset,0,height,render);
    finish=amdt_bidi_canvas_finish(cr);
    if(status==AMDT_OK) status=finish;
    if(status==AMDT_OK) *out=b; else amdt_cairo_bitmap_free(b);
    return status;
}
amdt_status amdt_cairo_render_bidi_scope(const amdt_bidi_shape_analysis *a,
                                        const amdt_cairo_fonts *fonts,uint32_t width,uint32_t height,
                                        const amdt_bidi_wrap_options *fit_options,
                                        amdt_cairo_bidi_scope_stats *stats,amdt_cairo_bitmap **out)
{
    amdt_cairo_bidi_scope *s=NULL;
    amdt_status status;
    if(!out) return AMDT_INVALID_ARGUMENT;
    *out=NULL;
    if(!height) return AMDT_INVALID_ARGUMENT;
    if(height>IMAGE_LIMIT) return AMDT_LIMIT;
    status=amdt_cairo_bidi_scope_build(a,fonts,width,fit_options,&s);
    if(status==AMDT_OK) status=amdt_cairo_bidi_scope_render(s,height,NULL,out);
    if(status==AMDT_OK && stats) *stats=s->stats;
    amdt_cairo_bidi_scope_free(s); return status;
}
/* Literal-block adapter. Reuse the existing layout, syntax and actual
 * draw_line path, with retained cluster stops for document interaction.
 * Literal HTML remains inert; source-order Unicode islands are optional. */
typedef struct { uint32_t line,x,offset; uint8_t affinities; } literal_stop;
struct amdt_bidi_literal {
    amdt_cairo_page *page;
    literal_stop *stops;
    uint32_t leaf,count,capacity,limit;
    amdt_bidi_literal_stats stats;
};
void amdt_bidi_literal_free(amdt_bidi_literal *l)
{
    if(l) { amdt_cairo_page_free(l->page); free(l->stops); free(l); }
}
const amdt_layout *amdt_bidi_literal_layout(const amdt_bidi_literal *l)
{ return l?l->page->layout:NULL; }
amdt_bidi_literal_stats amdt_bidi_literal_work(const amdt_bidi_literal *l)
{ amdt_bidi_literal_stats z={0}; return l?l->stats:z; }
uint32_t amdt_bidi_literal_stop_count(const amdt_bidi_literal *l) { return l?l->count:0; }
amdt_status amdt_bidi_literal_stop_at(const amdt_bidi_literal *l,uint32_t i,
                                      amdt_bidi_visual_stop *out,uint32_t *y,uint32_t *height)
{
    const literal_stop *stop;
    const amdt_line *line;
    if(!l || i>=l->count || !out || !y || !height) return AMDT_INVALID_ARGUMENT;
    stop=&l->stops[i]; line=amdt_layout_line(l->page->layout,stop->line);
    *out=(amdt_bidi_visual_stop){stop->line,stop->x,stop->offset,stop->affinities};
    *y=line->y; *height=line->ascent+line->descent;
    return AMDT_OK;
}
static uint8_t literal_mask(amdt_display_affinity a)
{ return a==AMDT_DISPLAY_BEFORE?AMDT_VISUAL_BEFORE:a==AMDT_DISPLAY_AFTER?AMDT_VISUAL_AFTER:0; }
static amdt_status literal_add(amdt_bidi_literal *l,uint32_t line,uint32_t x,uint32_t offset,amdt_display_affinity a)
{
    literal_stop *q;
    amdt_status status;
    if(l->count) {
        q=&l->stops[l->count-1];
        if(q->line==line && q->x==x && q->offset==offset) {
            q->affinities|=literal_mask(a); return AMDT_OK;
        }
    }
    status=amdt_grow(&l->stops,&l->capacity,l->count,l->limit,sizeof(*l->stops));
    if(status!=AMDT_OK) return status;
    l->stops[l->count++]=(literal_stop){line,x,offset,literal_mask(a)};
    return AMDT_OK;
}
static amdt_status literal_fragment(amdt_bidi_literal *l,uint32_t line,const amdt_fragment *f,uint32_t max_glyphs)
{
    shaped_span span={0};
    amdt_status s=shape_fragment(l->page,f,&span);
    uint32_t i=0,x=f->x,end=logical_end(f),logical_right=end;
    int rtl;
    if(s!=AMDT_OK) return s;
    rtl=span.run->direction==AMDT_HB_RTL;
    if(rtl) l->stats.rtl_fragments++;
    if(span.escaped) l->stats.escaped_fragments++;
    if(span.run->count>max_glyphs-l->stats.glyphs) { span_free(&span); return AMDT_LIMIT; }
    l->stats.glyphs+=span.run->count;
    if(!cluster_geometry(f,span.run)) {
        s=literal_add(l,line,x,rtl?end:f->offset,rtl?AMDT_DISPLAY_BEFORE:AMDT_DISPLAY_AFTER);
        if(s==AMDT_OK) s=literal_add(l,line,x+f->advance,rtl?f->offset:end,
                                      rtl?AMDT_DISPLAY_AFTER:AMDT_DISPLAY_BEFORE);
    } else {
        while(i<span.run->count) {
            int64_t advance;
            uint32_t j=cluster_next(span.run,i,&advance);
            uint32_t a=f->offset+span.run->glyphs[i].cluster;
            uint32_t b=rtl?logical_right:j<span.run->count?f->offset+span.run->glyphs[j].cluster:end;
            logical_right=a;
            if(a>=b || b>end || advance<0 || advance>UINT32_MAX-x) { s=AMDT_RENDER_ERROR; break; }
            s=literal_add(l,line,x,rtl?b:a,rtl?AMDT_DISPLAY_BEFORE:AMDT_DISPLAY_AFTER);
            if(s!=AMDT_OK) break;
            x+=(uint32_t)advance;
            s=literal_add(l,line,x,rtl?a:b,rtl?AMDT_DISPLAY_AFTER:AMDT_DISPLAY_BEFORE);
            if(s!=AMDT_OK) break;
            i=j;
        }
        if(s==AMDT_OK && x!=f->x+f->advance) s=AMDT_RENDER_ERROR;
    }
    span_free(&span); return s;
}
amdt_status amdt_bidi_literal_build(const amdt_document *doc,uint32_t block,
                                    const amdt_cairo_fonts *fonts,uint32_t width,
                                    uint32_t max_bytes,uint32_t max_lines,uint32_t max_fragments,uint32_t max_glyphs,
                                    int (*cancel)(void *),void *context,amdt_bidi_literal **out)
{
    const amdt_node *n=amdt_get_node(doc,block),*leaf=NULL;
    amdt_bidi_literal *l=NULL;
    amdt_view text={NULL,0};
    uint32_t i,j,offset=0;
    amdt_status s;
    if(!out) return AMDT_INVALID_ARGUMENT;
    *out=NULL;
    if(!n || (n->kind!=AMDT_CODE_BLOCK && n->kind!=AMDT_HTML_BLOCK)) return AMDT_INVALID_ARGUMENT;
    if(!max_lines || !max_fragments || !max_glyphs) return AMDT_LIMIT;
    /* The parser coalesces adjacent literal callbacks into one semantic
     * leaf. Validate that contract rather than silently drop a leaf. */
    if(n->first_child!=AMDT_NONE) {
        leaf=amdt_get_node(doc,n->first_child);
        if(n->first_child!=n->last_child || !leaf ||
           leaf->kind!=(n->kind==AMDT_CODE_BLOCK?AMDT_CODE_TEXT:AMDT_HTML_TEXT)) return AMDT_RENDER_ERROR;
        text=amdt_string(doc,leaf->text);
        if(text.length>max_bytes) return AMDT_LIMIT;
    }
    if(cancel && cancel(context)) return AMDT_CANCELLED;
    l=calloc(1,sizeof(*l)); if(!l) return AMDT_OUT_OF_MEMORY;
    l->leaf=n->first_child; l->stats.bytes=(uint32_t)text.length;
    /* Bound all stops by glyph/fragment endpoints plus line start/end.
     * The page caller supplies capped aggregate budgets. */
    {
        uint64_t limit=2u*((uint64_t)max_glyphs+max_fragments+max_lines)+2u;
        l->limit=limit>AMDT_UNLIMITED?AMDT_UNLIMITED:(uint32_t)limit;
    }
    s=cairo_page_root(doc,fonts,width,block,max_lines,max_fragments,cancel,context,&l->page);
    if(s!=AMDT_OK) goto fail;
    l->stats.lines=amdt_layout_line_count(l->page->layout);
    l->stats.fragments=amdt_layout_fragment_count(l->page->layout);
    for(i=0;i<l->stats.lines;i++) {
        const amdt_line *line=amdt_layout_line(l->page->layout,i);
        uint32_t right=line->x+line->width;
        if(cancel && cancel(context)) { s=AMDT_CANCELLED; goto fail; }
        if(line->flags&AMDT_LINE_CODE_HEADER) continue;
        if(!text.length) {
            if(line->fragment_count) { s=AMDT_RENDER_ERROR; goto fail; }
            continue;
        }
        if(!line->fragment_count) {
            s=literal_add(l,i,line->x,offset,AMDT_DISPLAY_AFTER); if(s!=AMDT_OK) goto fail;
        }
        for(j=0;j<line->fragment_count;j++) {
            const amdt_fragment *f=amdt_layout_fragment(l->page->layout,line->first_fragment+j);
            if(cancel && cancel(context)) { s=AMDT_CANCELLED; goto fail; }
            if(f->node!=l->leaf || f->offset!=offset || !f->length ||
               f->length>text.length-offset) { s=AMDT_RENDER_ERROR; goto fail; }
            s=literal_fragment(l,i,f,max_glyphs); if(s!=AMDT_OK) goto fail;
            offset+=f->length;
        }
        /* Newline bytes close the line but do not produce a glyph.
         * Preserve an explicit logical edge for terminal line endings,
         * plus a separate next-line start when present. CRLF atomic. */
        if(offset<text.length && (text.data[offset]=='\n' || text.data[offset]=='\r')) {
            s=literal_add(l,i,right,offset,AMDT_DISPLAY_BEFORE); if(s!=AMDT_OK) goto fail;
            if(text.data[offset]=='\r' && offset+1<text.length && text.data[offset+1]=='\n') offset++;
            offset++;
            s=literal_add(l,i,right,offset,AMDT_DISPLAY_BEFORE); if(s!=AMDT_OK) goto fail;
        } else {
            s=literal_add(l,i,right,offset,AMDT_DISPLAY_BEFORE); if(s!=AMDT_OK) goto fail;
        }
    }
    if(offset!=text.length) { s=AMDT_RENDER_ERROR; goto fail; }
    *out=l; return AMDT_OK;
fail:
    amdt_bidi_literal_free(l); return s;
}
amdt_status amdt_bidi_literal_semantic(const amdt_bidi_literal *l,amdt_bidi_visual_position pos,amdt_caret *out)
{
    if(!l || !out || pos.stop>=l->count || !(l->stops[pos.stop].affinities&literal_mask(pos.affinity)))
        return AMDT_INVALID_ARGUMENT;
    *out=(amdt_caret){l->leaf,l->stops[pos.stop].offset}; return AMDT_OK;
}
uint32_t amdt_bidi_literal_find(const amdt_bidi_literal *l,amdt_caret caret,amdt_display_affinity affinity)
{
    uint32_t i;
    if(!l || caret.node!=l->leaf) return AMDT_NONE;
    for(i=0;i<l->count;i++)
        if(l->stops[i].offset==caret.offset && (l->stops[i].affinities&literal_mask(affinity))) return i;
    return AMDT_NONE;
}
amdt_status amdt_bidi_literal_hit(const amdt_bidi_literal *l,int64_t x,int64_t y,amdt_bidi_visual_position *out)
{
    uint32_t i,best=AMDT_NONE,line=AMDT_NONE;
    uint64_t dy=UINT64_MAX,dx=UINT64_MAX;
    if(!l || !out || !l->count) return AMDT_INVALID_ARGUMENT;
    for(i=0;i<l->count;i++) {
        const literal_stop *p=&l->stops[i];
        const amdt_line *r=amdt_layout_line(l->page->layout,p->line);
        uint64_t v=distance(y,r->y,(int64_t)r->y+r->ascent+r->descent-1);
        uint64_t h=distance(x,p->x,p->x);
        if(v<dy) { dy=v; dx=UINT64_MAX; line=p->line; }
        if(p->line!=line) continue;
        if(h<dx || (h==dx && best!=AMDT_NONE && p->x>l->stops[best].x)) { dx=h; best=i; }
    }
    if(best==AMDT_NONE) return AMDT_INVALID_ARGUMENT;
    *out=(amdt_bidi_visual_position){best,l->stops[best].affinities&AMDT_VISUAL_AFTER?AMDT_DISPLAY_AFTER:AMDT_DISPLAY_BEFORE};
    return AMDT_OK;
}
amdt_status amdt_bidi_literal_paint(const amdt_bidi_literal *l,cairo_t *cr,double x,double y,
                                    double top,double bottom,
                                    const amdt_cairo_render_options *options,const amdt_bidi_visual_position *caret)
{
    uint32_t i;
    amdt_status s=AMDT_OK;
    amdt_caret dummy;
    if(!l || !cr || (caret && amdt_bidi_literal_semantic(l,*caret,&dummy)!=AMDT_OK)) return AMDT_INVALID_ARGUMENT;
    cairo_save(cr); cairo_translate(cr,x,y);
    for(i=0;i<l->stats.lines;i++) {
        const amdt_line *line=amdt_layout_line(l->page->layout,i);
        double reach=portfolio_reach(&l->page->fonts);
        if(y+px((uint64_t)line->y+line->ascent+line->descent)+reach<top) continue;
        if(y+px(line->y)-reach>bottom) break;
        s=draw_line(cr,l->page,line,options);
        if(s!=AMDT_OK) break;
    }
    if(s==AMDT_OK && caret) {
        const literal_stop *stop=&l->stops[caret->stop];
        const amdt_line *line=amdt_layout_line(l->page->layout,stop->line);
        cairo_set_source_rgb(cr,0.12,0.15,0.19);
        cairo_rectangle(cr,px(stop->x),px(line->y),1,px((uint64_t)line->ascent+line->descent));
        cairo_fill(cr);
    }
    cairo_restore(cr);
    return s==AMDT_OK?cstatus(cairo_status(cr)):s;
}
#endif
