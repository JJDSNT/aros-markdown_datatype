/* The pages of Cairo behind the controller of amdt_viewer.c. */
#include "amdt_viewer.h"
#ifdef AMDT_WITH_BIDI_SHAPING
#include "amdt_viewer_bidi.h"
#endif

#include <stdlib.h>
#include <string.h>

typedef struct {
    amdt_cairo_fonts fonts;
#ifdef AMDT_WITH_BIDI_SHAPING
    amdt_bidi_page_options options;
#endif
} page_context;

static amdt_status context_new(const amdt_cairo_fonts *fonts,page_context **out)
{
    if(!fonts) return AMDT_INVALID_ARGUMENT;
    *out=calloc(1,sizeof(**out));
    if(!*out) return AMDT_OUT_OF_MEMORY;
    (*out)->fonts=*fonts; return AMDT_OK;
}

/* The original page. Its positions are semantic carets: scope is the node,
 * stop the offset. It has no caret to show and no keyboard. */
static amdt_status page_build(void *context,const amdt_document *doc,uint32_t width,const void *previous,void **out)
{
    page_context *c=context;
    amdt_cairo_page *page=NULL;
    amdt_status s;
    (void)previous;
    s=amdt_cairo_page_build(doc,&c->fonts,width,&page);
    if(s==AMDT_OK) (void)amdt_cairo_page_prepare_viewport(page);
    *out=page; return s;
}
static void page_free(void *page) { amdt_cairo_page_free(page); }
static uint32_t page_width(const void *page) { return amdt_cairo_page_width(page); }
static uint32_t page_height(const void *page) { return amdt_cairo_page_height(page); }
static int page_anchor(const void *page,const amdt_navigation *nav,uint32_t *y)
{ return amdt_cairo_anchor_scroll(page,nav,y); }
static amdt_status page_action(const void *page,uint32_t w,uint32_t h,int32_t x,int32_t y,
                               uint32_t sx,uint32_t sy,amdt_action *a)
{ return amdt_cairo_action_at(page,w,h,x,y,sx,sy,a); }
static amdt_status page_caret(const void *page,int32_t x,int32_t y,uint32_t sx,uint32_t sy,amdt_page_position *out)
{
    amdt_caret caret;
    amdt_status s=amdt_cairo_caret_at(page,x,y,sx,sy,&caret);
    if(s!=AMDT_OK) return s;
    if(caret.node==AMDT_NONE) return AMDT_INVALID_ARGUMENT;
    *out=(amdt_page_position){caret.node,{caret.offset,AMDT_DISPLAY_AFTER}};
    return AMDT_OK;
}
static amdt_status page_selection(const void *page,amdt_page_position a,amdt_page_position b,amdt_selection *out)
{
    return amdt_selection_init(amdt_layout_document(amdt_cairo_page_layout(page)),
                               (amdt_caret){a.scope,a.position.stop},(amdt_caret){b.scope,b.position.stop},out);
}
static const amdt_page_ops page_ops={
    .build=page_build,.free_page=page_free,.free_context=free,.width=page_width,.height=page_height,
    .anchor_scroll=page_anchor,.action_at=page_action,.caret_at=page_caret,.selection=page_selection
};

amdt_status amdt_viewer_create(const amdt_document *doc,const amdt_cairo_fonts *fonts,
                               uint32_t width,uint32_t height,amdt_viewer **out)
{
    page_context *c;
    amdt_status s;
    if(!out) return AMDT_INVALID_ARGUMENT;
    *out=NULL;
    s=context_new(fonts,&c); if(s!=AMDT_OK) return s;
    return amdt_viewer_create_page(doc,&page_ops,c,width,height,out);
}
const amdt_cairo_page *amdt_viewer_page(const amdt_viewer *v)
{ return amdt_viewer_page_of(v,&page_ops); }

#ifdef AMDT_WITH_BIDI_SHAPING
static amdt_status bidi_build(void *context,const amdt_document *doc,uint32_t width,const void *previous,void **out)
{
    page_context *c=context;
    amdt_bidi_page_options options=c->options;
    amdt_cairo_bidi_page *page=NULL;
    amdt_status s;
    if(previous) options.previous=previous;
    s=amdt_cairo_bidi_page_build(doc,&c->fonts,width,&options,&page);
    *out=page; return s;
}
static void bidi_free(void *page) { amdt_cairo_bidi_page_free(page); }
static uint32_t bidi_width(const void *page) { return amdt_cairo_bidi_page_width(page); }
static uint32_t bidi_height(const void *page) { return amdt_cairo_bidi_page_height(page); }
static int bidi_anchor(const void *page,const amdt_navigation *nav,uint32_t *y)
{ return amdt_cairo_bidi_page_anchor_scroll(page,nav,y); }
static amdt_status bidi_action(const void *page,uint32_t w,uint32_t h,int32_t x,int32_t y,
                               uint32_t sx,uint32_t sy,amdt_action *a)
{ *a=amdt_cairo_bidi_page_action_at(page,w,h,x,y,sx,sy); return AMDT_OK; }
static amdt_status bidi_caret(const void *page,int32_t x,int32_t y,uint32_t sx,uint32_t sy,amdt_page_position *out)
{ return amdt_cairo_bidi_page_caret_at(page,x,y,sx,sy,out); }
static amdt_status bidi_selection(const void *page,amdt_page_position a,amdt_page_position b,amdt_selection *out)
{ return amdt_cairo_bidi_page_selection(page,a,b,out); }
static amdt_status bidi_semantic(const void *page,amdt_page_position p,amdt_caret *out)
{ return amdt_cairo_bidi_page_semantic(page,p,out); }
static amdt_status bidi_find(const void *page,amdt_caret caret,amdt_display_affinity affinity,amdt_page_position *out)
{ return amdt_cairo_bidi_page_find_semantic(page,caret,affinity,out); }
static amdt_status bidi_edge(const void *page,int end,amdt_page_position *out)
{ return amdt_cairo_bidi_page_edge(page,end,out); }
static amdt_status bidi_step(const void *page,amdt_page_position from,int direction,amdt_page_position *out)
{ return amdt_cairo_bidi_page_step(page,from,direction,out); }
static amdt_status bidi_point(const void *page,amdt_page_position p,uint32_t *x,uint32_t *y)
{ return amdt_cairo_bidi_page_caret_point(page,p,x,y); }
static amdt_status bidi_vertical(const void *page,amdt_page_position from,int direction,uint32_t x,
                                 amdt_page_position *out)
{ return amdt_cairo_bidi_page_vertical(page,from,direction,x,out); }
static amdt_status bidi_rect(const void *page,amdt_page_position p,amdt_page_rect *out)
{ return amdt_cairo_bidi_page_caret_rect(page,p,out); }
static amdt_status bidi_target(const void *page,uint32_t node,amdt_page_rect *out,uint32_t capacity,uint32_t *count)
{ return amdt_cairo_bidi_page_target(page,node,out,capacity,count); }
static amdt_status bidi_next(const void *page,uint32_t from,int direction,uint32_t top,uint32_t bottom,uint32_t *node)
{ return amdt_cairo_bidi_page_next_target(page,from,direction,top,bottom,node); }
static amdt_status bidi_all(const void *page,amdt_selection *out)
{ return amdt_cairo_bidi_page_select_all(page,out); }
static const amdt_page_ops bidi_ops={
    .build=bidi_build,.free_page=bidi_free,.free_context=free,.width=bidi_width,.height=bidi_height,
    .anchor_scroll=bidi_anchor,.action_at=bidi_action,.caret_at=bidi_caret,.selection=bidi_selection,
    .semantic=bidi_semantic,.find_semantic=bidi_find,.edge=bidi_edge,.step=bidi_step,.caret_point=bidi_point,
    .vertical=bidi_vertical,.caret_rect=bidi_rect,.target=bidi_target,.next_target=bidi_next,.select_all=bidi_all
};

amdt_status amdt_viewer_create_bidi(const amdt_document *doc,const amdt_cairo_fonts *fonts,
                                    uint32_t width,uint32_t height,const amdt_bidi_page_options *options,
                                    amdt_viewer **out)
{
    page_context *c;
    amdt_status s;
    if(!out) return AMDT_INVALID_ARGUMENT;
    *out=NULL;
    s=context_new(fonts,&c); if(s!=AMDT_OK) return s;
    if(options) c->options=*options;
    else amdt_bidi_page_options_init(&c->options);
    return amdt_viewer_create_page(doc,&bidi_ops,c,width,height,out);
}
const amdt_cairo_bidi_page *amdt_viewer_bidi_page(const amdt_viewer *v)
{ return amdt_viewer_page_of(v,&bidi_ops); }
void amdt_viewer_bidi_pictures(amdt_viewer *v,const amdt_pictures *pictures)
{
    page_context *c=amdt_viewer_context_of(v,&bidi_ops);
    if(c) c->options.pictures=pictures;
}
#endif

amdt_status amdt_viewer_render(const amdt_viewer *v,int syntax_highlight,amdt_cairo_bitmap **out)
{
    amdt_viewer_state at;
    amdt_cairo_render_options options;
    amdt_status s;
    if(!out) return AMDT_INVALID_ARGUMENT;
    *out=NULL;
    s=amdt_viewer_state_get(v,&at); if(s!=AMDT_OK) return s;
    options.selection=amdt_viewer_selection(v); options.syntax_highlight=syntax_highlight;
#ifdef AMDT_WITH_BIDI_SHAPING
    if(amdt_viewer_bidi_page(v)) {
        amdt_page_position caret;
        int shown=amdt_viewer_caret_get(v,&caret)==AMDT_OK;
        amdt_bidi_page_render_options bidi={options.selection,shown?&caret:NULL,syntax_highlight,amdt_viewer_outlined(v)};
        return amdt_cairo_bidi_page_render_ex(amdt_viewer_bidi_page(v),at.width,at.height,at.scroll_x,at.scroll_y,&bidi,out);
    }
#endif
    return amdt_cairo_render_ex(amdt_viewer_page(v),at.width,at.height,at.scroll_x,at.scroll_y,&options,out);
}
