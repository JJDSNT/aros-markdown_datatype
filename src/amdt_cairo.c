#include "amdt_cairo.h"
#include "amdt_hb.h"

#include <cairo.h>
#include <cairo-ft.h>
#include <ft2build.h>
#include FT_FREETYPE_H

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define IMAGE_LIMIT 4096u
#define FONT_LIMIT (64u * 1024u * 1024u)
#define RENDER_FRAGMENT_LIMIT 100000u
#define RENDER_LINE_LIMIT 100000u

typedef struct {
    FT_Library library;
    FT_Face face;
    unsigned char *bytes;
} ft_owner;

struct amdt_cairo_font {
    amdt_hb_font *hb;
    cairo_font_face_t *face;
    uint32_t size;
};

struct amdt_cairo_page {
    const amdt_document *doc;
    amdt_cairo_fonts fonts;
    amdt_layout *layout;
    uint32_t width, padding;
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
    owner=NULL; /* transferred even if Cairo later retains the face */
    f->size=pixel_size;
    *out=f; f=NULL;
done:
    amdt_cairo_font_free(f);
    ft_owner_free(owner);
    return status;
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

static const amdt_hb_font *select_hb(void *p, amdt_style s)
{
    const amdt_cairo_font *f=select_font(p,s);
    return f?f->hb:NULL;
}

amdt_status amdt_cairo_page_build(const amdt_document *doc,const amdt_cairo_fonts *fonts,
                                 uint32_t width,amdt_cairo_page **out)
{
    amdt_cairo_page *page;
    amdt_layout_options options;
    amdt_hb_measure_context mc;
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
    page->padding=width/4<12?width/4:12; page->width=width-2*page->padding;
    mc.context=&page->fonts; mc.select=select_hb;
    amdt_layout_options_init(&options);
    options.width=page->width*64u; options.indent=28u*64u; options.block_gap=7u*64u;
    options.min_ascent=base->ascent; options.min_descent=base->descent;
    options.max_fragments=RENDER_FRAGMENT_LIMIT; options.max_lines=RENDER_LINE_LIMIT;
    options.table_padding=6u*64u;
    options.measure=amdt_hb_measure; options.measure_context=&mc;
    amdt_hb_run_free(base);
    status=amdt_layout_build(doc,&options,&page->layout);
    if (status!=AMDT_OK) { amdt_cairo_page_free(page); return status; }
    *out=page;
    return AMDT_OK;
}

void amdt_cairo_page_free(amdt_cairo_page *page)
{
    if (!page) return;
    amdt_layout_free(page->layout);
    free(page);
}

const amdt_layout *amdt_cairo_page_layout(const amdt_cairo_page *page)
{ return page?page->layout:NULL; }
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
static amdt_status draw_run(cairo_t *cr,const amdt_cairo_font *font,const amdt_hb_run *run,
                            double x,double baseline)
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
    cairo_show_glyphs(cr,glyphs,(int)run->count);
    status=cstatus(cairo_status(cr));
    cairo_glyph_free(glyphs);
    return status;
}

static amdt_status draw_fragment(cairo_t *cr,const amdt_cairo_page *page,
                                 const amdt_line *line,const amdt_fragment *f)
{
    const amdt_node *node=amdt_get_node(page->doc,f->node);
    const amdt_cairo_font *font=select_font(&page->fonts,f->style);
    amdt_view v;
    const char *s;
    size_t n;
    amdt_hb_run *run=NULL;
    amdt_status status;
    double x=px(f->x), baseline=raster_baseline(line);
    if (!node || !font) return AMDT_INVALID_ARGUMENT;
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
    status=amdt_hb_shape(font->hb,s,n,AMDT_HB_AUTO,&run);
    if (status!=AMDT_OK) return status;
    /* Fail transactionally if layout and drawing selected different metrics. */
    if (run->direction!=AMDT_HB_LTR || run->missing ||
        ((f->flags&AMDT_FRAGMENT_TAB)?
            (run->x_advance<=0 || (uint64_t)f->advance>(uint64_t)run->x_advance*AMDT_DEFAULT_TAB_COLUMNS || !f->advance):
            run->x_advance!=f->advance) || run->ascent!=f->ascent || run->descent!=f->descent) {
        amdt_hb_run_free(run); return AMDT_RENDER_ERROR;
    }
    if (f->style.flags&AMDT_STYLE_LINK) cairo_set_source_rgb(cr,0.10,0.30,0.70);
    else cairo_set_source_rgb(cr,0.12,0.15,0.19);
    status=(f->flags&AMDT_FRAGMENT_TAB)?AMDT_OK:draw_run(cr,font,run,x,baseline);
    amdt_hb_run_free(run);
    if (status!=AMDT_OK) return status;
    if (f->style.flags&AMDT_STYLE_LINK) {
        cairo_rectangle(cr,x,baseline+1,px(f->advance),1);
        cairo_fill(cr);
    }
    if (f->style.flags&AMDT_STYLE_STRIKE) {
        cairo_rectangle(cr,x,baseline-font->size*0.30,px(f->advance),1);
        cairo_fill(cr);
    }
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
                    raster_baseline(line));
    amdt_hb_run_free(run);
    return status;
}

static amdt_status draw_line(cairo_t *cr,const amdt_cairo_page *page,const amdt_line *line)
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
    for (i=0;i<line->fragment_count;++i) {
        const amdt_fragment *f=amdt_layout_fragment(page->layout,line->first_fragment+i);
        if (!f) return AMDT_INVALID_ARGUMENT;
        if (f->cell!=AMDT_NONE) {
            const amdt_cell_box *box=amdt_layout_cell(page->layout,f->cell);
            if (!box) return AMDT_INVALID_ARGUMENT;
            cairo_save(cr);
            cairo_rectangle(cr,px(box->x),px(box->y),px(box->width),px(box->height));
            cairo_clip(cr);
            status=draw_fragment(cr,page,line,f);
            cairo_restore(cr);
        } else status=draw_fragment(cr,page,line,f);
        if (status!=AMDT_OK) return status;
    }
    return cstatus(cairo_status(cr));
}

amdt_status amdt_cairo_render(const amdt_cairo_page *page,uint32_t width,uint32_t height,
                             uint32_t scroll_x,uint32_t scroll_y,amdt_cairo_bitmap **out)
{
    amdt_cairo_bitmap *b=NULL;
    cairo_t *cr=NULL;
    cairo_font_options_t *options=NULL;
    amdt_status status;
    uint32_t i;
    if (!out) return AMDT_INVALID_ARGUMENT;
    *out=NULL;
    if (!page || !width || !height) return AMDT_INVALID_ARGUMENT;
    if (width>IMAGE_LIMIT || height>IMAGE_LIMIT ||
        scroll_x>0x3fffffffu/64u || scroll_y>0x3fffffffu/64u) return AMDT_LIMIT;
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
    cairo_font_options_set_hint_style(options,CAIRO_HINT_STYLE_NONE);
    cairo_font_options_set_hint_metrics(options,CAIRO_HINT_METRICS_OFF);
    cairo_font_options_set_antialias(options,CAIRO_ANTIALIAS_GRAY);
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
    /* Draw all bounded lines under the viewport clip. Avoid culling by
     * advance boxes: ink may extend beyond those boxes. Tile/cull later. */
    for (i=0;i<amdt_layout_line_count(page->layout);++i) {
        const amdt_line *line=amdt_layout_line(page->layout,i);
        status=draw_line(cr,page,line);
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
