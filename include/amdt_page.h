#ifndef AMDT_PAGE_H
#define AMDT_PAGE_H
#include "amdt_action.h"
#include "amdt_display.h"
#ifdef __cplusplus
extern "C" {
#endif
/* What the viewport controller asks of a laid out page, whatever draws it.
 * No graphics library is known here. */
typedef struct {
    uint32_t stop; /* visual stop index in THIS geometry, not stable on reflow */
    amdt_display_affinity affinity;
} amdt_visual_position;
typedef struct {
    uint32_t scope;
    amdt_visual_position position; /* stop index in this scope */
} amdt_page_position; /* made and understood by one page only */
typedef struct { uint32_t x,y,width,height; } amdt_page_rect; /* document pixels */

/* A page is immutable. Pointer positions are viewport pixels, scroll offsets
 * document pixels. `context` is the maker's own: fonts and options. */
typedef struct {
    /* previous: the page now shown, or NULL. On failure *page is NULL. */
    amdt_status (*build)(void *context,const amdt_document *,uint32_t width,const void *previous,void **page);
    void (*free_page)(void *page);
    void (*free_context)(void *context);
    uint32_t (*width)(const void *page);
    uint32_t (*height)(const void *page);
    int (*anchor_scroll)(const void *page,const amdt_navigation *,uint32_t *y);
    amdt_status (*action_at)(const void *page,uint32_t width,uint32_t height,int32_t x,int32_t y,
                             uint32_t scroll_x,uint32_t scroll_y,amdt_action *);
    /* INVALID_ARGUMENT: no text there. */
    amdt_status (*caret_at)(const void *page,int32_t x,int32_t y,uint32_t scroll_x,uint32_t scroll_y,
                            amdt_page_position *);
    amdt_status (*selection)(const void *page,amdt_page_position from,amdt_page_position to,amdt_selection *);

    /* The caret and the keyboard: all of these, or `step` NULL and none. Their
     * meaning is that of the functions of the same name in
     * amdt_cairo_bidi_page.h. */
    amdt_status (*semantic)(const void *page,amdt_page_position,amdt_caret *);
    amdt_status (*find_semantic)(const void *page,amdt_caret,amdt_display_affinity,amdt_page_position *);
    amdt_status (*edge)(const void *page,int end,amdt_page_position *);
    amdt_status (*step)(const void *page,amdt_page_position from,int direction,amdt_page_position *);
    amdt_status (*caret_point)(const void *page,amdt_page_position,uint32_t *x_26_6,uint32_t *y_26_6);
    amdt_status (*vertical)(const void *page,amdt_page_position from,int direction,uint32_t preferred_x_26_6,
                            amdt_page_position *);
    amdt_status (*caret_rect)(const void *page,amdt_page_position,amdt_page_rect *);
    amdt_status (*target)(const void *page,uint32_t node,amdt_page_rect *,uint32_t capacity,uint32_t *count);
    amdt_status (*next_target)(const void *page,uint32_t from,int direction,uint32_t top,uint32_t bottom,
                               uint32_t *node);
    amdt_status (*select_all)(const void *page,amdt_selection *);
    /* The button of a code block, where target gives the whole block; else NULL. */
    amdt_status (*button)(const void *page,uint32_t node,amdt_page_rect *,uint32_t *count);
} amdt_page_ops;
#ifdef __cplusplus
}
#endif
#endif
