#ifndef AMDT_CONTROLLER_H
#define AMDT_CONTROLLER_H
#include "amdt_page.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Optional, serialized, single-document viewport controller. No OS I/O.
 * Owns the current page; borrows the document until free. Knows no graphics
 * library: amdt_viewer.h and amdt_viewer_bidi.h give it the pages of Cairo.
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

/* The controller of a page that `ops` makes. Takes `context`, also on failure:
 * freed by ops->free_context. ops must outlive the viewer. */
amdt_status amdt_viewer_create_page(const amdt_document *doc,const amdt_page_ops *ops,void *context,
                                    uint32_t width,uint32_t height,amdt_viewer **out);
void amdt_viewer_free(amdt_viewer *viewer);
amdt_status amdt_viewer_state_get(const amdt_viewer *viewer,amdt_viewer_state *out);
/* The page now shown, if `ops` made it, else NULL. Borrowed; invalidated by a
 * successful width change/free. */
const void *amdt_viewer_page_of(const amdt_viewer *viewer,const amdt_page_ops *ops);
/* The context that it was made with, if its pages come from `ops`, else NULL. */
void *amdt_viewer_context_of(const amdt_viewer *viewer,const amdt_page_ops *ops);
/* Rebuild on width change only. On failure retain page, selection, gesture,
 * scroll and history. On changed geometry cancel an active gesture, re-resolve the
 * current history anchor on the new layout and clamp both axes. */
/* The same page made again, because what its context gives has changed, as when
 * pictures have come: the text at the top of the view stays there, also for the
 * locations to go back to. On failure nothing changes. */
amdt_status amdt_viewer_refresh(amdt_viewer *);
amdt_status amdt_viewer_resize(amdt_viewer *viewer,uint32_t width,uint32_t height);
/* Absolute scroll, clamped. Moving cancels a pending gesture; contrast
 * the explicit selection-preserving drag-scroll tick below. */
amdt_status amdt_viewer_scroll(amdt_viewer *viewer,uint32_t x,uint32_t y);
int amdt_viewer_back(amdt_viewer *viewer);
/* The places to go back to, for a document that is shown again later by another
 * viewer. `top` finds the last of them again in another width. Set checks the
 * nodes, as the document may have changed, and leaves out what is gone. */
typedef struct {
    uint32_t width,count,focus;
    amdt_caret top;
    struct { uint32_t x,y,anchor; } place[AMDT_VIEWER_HISTORY_LIMIT];
} amdt_viewer_history;
void amdt_viewer_history_get(const amdt_viewer *viewer,amdt_viewer_history *out);
void amdt_viewer_history_set(amdt_viewer *viewer,const amdt_viewer_history *from);
/* Show a heading, or 0 for the start, in place of the current place. */
void amdt_viewer_begin(amdt_viewer *viewer,uint32_t heading);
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

/* Caret and keyboard. INVALID_ARGUMENT with a page that has none (amdt_page.h).
 *
 * A plain click shows a caret; a drag retains anchor and visual affinity.
 * Width reflow restores exact semantic boundary + affinity or hides the
 * visual caret when that edge is no longer represented. Logical selection
 * remains independent. The returned position belongs to the current page. */
amdt_status amdt_viewer_caret_get(const amdt_viewer *,amdt_page_position *);
amdt_status amdt_viewer_caret_set(amdt_viewer *,amdt_caret,amdt_display_affinity);
/* Visual left/right by one retained stop, crossing scopes/literal blocks.
 * extend!=0 selects from the saved anchor; nonextend clears selection.
 * Without a caret a selection of other origin gives anchor and caret.
 * Initial move chooses visual document edge; at an edge the move is a no-op.
 * A keyboard move reveals the caret by clamped scroll, without history push.
 * No native keyboard mapping, focus or timer. */
amdt_status amdt_viewer_step(amdt_viewer *,int direction,int extend);
/* Up/down in physical line order, preserving an exact document-space
 * preferred X across consecutive vertical moves (including short lines).
 * A horizontal move, pointer press, caret set, explicit selection or
 * successful width reflow resets that goal. Same extend/edge semantics
 * as step; no native key mapping or focus. */
amdt_status amdt_viewer_vertical(amdt_viewer *,int direction,int extend);
amdt_status amdt_viewer_select_all(amdt_viewer *);
/* The link or code block that the keyboard acts on, 0 = none; outlined when
 * rendered. Step goes to the next (1) or previous (-1) one in document order,
 * starting from the view when none is in it, going on at the other end, and
 * scrolls it into view without a history entry. A press of the pointer takes
 * the focus away; scrolling, activating and going back do not. */
uint32_t amdt_viewer_focus(const amdt_viewer *);
/* The pointer without a button held: remembers the link or copy button under
 * it. Outside of the viewport there is none. A drag, a scroll, a new layout and
 * a followed link forget it. */
amdt_status amdt_viewer_hover(amdt_viewer *,int32_t x,int32_t y);
/* What to outline, 0 = none: the target under the pointer, else the focus. */
uint32_t amdt_viewer_outlined(const amdt_viewer *);
/* The target that a press holds down, 0 = none or it became a drag; its boxes,
 * in document pixels, are those of a button. */
uint32_t amdt_viewer_pressed(const amdt_viewer *);
amdt_status amdt_viewer_pressed_boxes(const amdt_viewer *,amdt_page_rect *,uint32_t capacity,uint32_t *count);
amdt_status amdt_viewer_focus_step(amdt_viewer *,int direction);
/* Where a search goes on: the selection, or an empty range at what is seen
 * first. */
amdt_status amdt_viewer_place(const amdt_viewer *,amdt_selection *out);
/* Select a range and scroll until its start is seen, with some lines around
 * it. No history entry. */
amdt_status amdt_viewer_show(amdt_viewer *,const amdt_selection *);
/* Select the word at a point of the viewport, as a double click does: the
 * run of letters, digits, '_' and non-ASCII characters around the position,
 * within one text leaf. Elsewhere the selection becomes empty. */
amdt_status amdt_viewer_select_word(amdt_viewer *,int32_t x,int32_t y);
#ifdef __cplusplus
}
#endif
#endif
