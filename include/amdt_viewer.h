#ifndef AMDT_VIEWER_H
#define AMDT_VIEWER_H
#include "amdt_cairo.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Optional, serialized, single-document viewport controller. No OS I/O.
 * Owns the current Cairo page; borrows document and fonts until free.
 * Separate instance per DataTypes object; do not use concurrently. */
typedef struct amdt_viewer amdt_viewer;
#define AMDT_VIEWER_HISTORY_LIMIT 32u
#define AMDT_VIEWER_DRAG_THRESHOLD 4u
#define AMDT_VIEWER_DRAG_SCROLL_MAX 48u

typedef struct {
    uint32_t width,height,scroll_x,scroll_y,max_x,max_y;
    int can_back,can_forward;
} amdt_viewer_state;

/* The event is a borrowed semantic intent, not confirmation of an OS
 * operation. Anchor events have already updated the local viewport;
 * external/relative/blocked/missing targets never do so. */
typedef struct {
    amdt_action action;
    amdt_navigation navigation;
} amdt_viewer_event;

amdt_status amdt_viewer_create(const amdt_document *doc,const amdt_cairo_fonts *fonts,
                               uint32_t width,uint32_t height,amdt_viewer **out);
void amdt_viewer_free(amdt_viewer *viewer);
amdt_status amdt_viewer_state_get(const amdt_viewer *viewer,amdt_viewer_state *out);
/* Borrowed for inspection only; invalidated by successful width change/free. */
const amdt_cairo_page *amdt_viewer_page(const amdt_viewer *viewer);
/* Rebuild on width change only. On failure retain page, selection, gesture,
 * scroll and history. On changed geometry cancel an active gesture, re-resolve the
 * current history anchor on the new layout and clamp both axes. */
amdt_status amdt_viewer_resize(amdt_viewer *viewer,uint32_t width,uint32_t height);
/* Absolute scroll, clamped. Moving cancels a pending gesture; contrast
 * the explicit selection-preserving drag-scroll tick below. */
amdt_status amdt_viewer_scroll(amdt_viewer *viewer,uint32_t x,uint32_t y);
int amdt_viewer_back(amdt_viewer *viewer);
int amdt_viewer_forward(amdt_viewer *viewer);

/* Primary pointer events; the native host handles focus/capture/buttons.
 * A drag starts after >=4 pixels on either axis and stays a drag until
 * release. Pressing a code button never starts a text selection.
 * Cancel retains the last completed/live selection, never emits an action.
 * Any release without a matching live press produces an empty event. */
amdt_status amdt_viewer_down(amdt_viewer *viewer,int32_t x,int32_t y);
amdt_status amdt_viewer_move(amdt_viewer *viewer,int32_t x,int32_t y);
/* Explicit host timer tick while the primary pointer is captured.
 * Outside the viewport, a live text drag scrolls each requested axis
 * 1..48 px per tick based on overshoot, clamped to page extent, then
 * updates its endpoint at the visible edge. No new history entry.
 * No scroll inside, after cancel/release or without a selectable press.
 * The host owns timer cadence, capture and redraw; no internal timer. */
amdt_status amdt_viewer_drag_scroll(amdt_viewer *viewer,int32_t x,int32_t y);
amdt_status amdt_viewer_up(amdt_viewer *viewer,int32_t x,int32_t y,amdt_viewer_event *out);
void amdt_viewer_cancel(amdt_viewer *viewer);
/* Keyboard/menu can activate a semantic target without a pointer gesture.
 * Passing a non-action node is invalid; no implicit external dispatch. */
amdt_status amdt_viewer_activate(amdt_viewer *viewer,uint32_t node,amdt_viewer_event *out);

/* Borrowed range, valid until the next viewer mutation/free. NULL = absent. */
const amdt_selection *amdt_viewer_selection(const amdt_viewer *viewer);
/* NULL clears; otherwise validate and copy. Cancels a pending gesture. */
amdt_status amdt_viewer_selection_set(amdt_viewer *viewer,const amdt_selection *range);
amdt_status amdt_viewer_copy_selection(const amdt_viewer *viewer,char *buffer,
                                      size_t capacity,size_t *length);
amdt_status amdt_viewer_render(const amdt_viewer *viewer,int syntax_highlight,
                              amdt_cairo_bitmap **out);
#ifdef __cplusplus
}
#endif
#endif
