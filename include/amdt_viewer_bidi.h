#ifndef AMDT_VIEWER_BIDI_H
#define AMDT_VIEWER_BIDI_H
#include "amdt_viewer.h"
#include "amdt_cairo_bidi_page.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Optional bidi backend for the same serialized per-document controller.
 * The document/fonts (and optional cancellation context) must outlive the
 * viewer. Link/copy events are intents only, never OS operations. All
 * existing viewer APIs except the legacy page accessor work on this mode. */
amdt_status amdt_viewer_create_bidi(const amdt_document *,const amdt_cairo_fonts *,
                                    uint32_t width,uint32_t height,const amdt_bidi_page_options *,
                                    amdt_viewer **);
const amdt_cairo_bidi_page *amdt_viewer_bidi_page(const amdt_viewer *);
/* A plain click shows a caret; a drag retains anchor and visual affinity.
 * Width reflow restores exact semantic boundary + affinity or hides the
 * visual caret when that edge is no longer represented. Logical selection
 * remains independent. The returned position belongs to the current page. */
amdt_status amdt_viewer_bidi_caret_get(const amdt_viewer *,amdt_bidi_page_position *);
amdt_status amdt_viewer_bidi_caret_set(amdt_viewer *,amdt_caret,amdt_display_affinity);
/* Visual left/right by one retained stop, crossing scopes/literal blocks.
 * extend!=0 selects from the saved anchor; nonextend clears selection.
 * Without a caret a selection of other origin gives anchor and caret.
 * Initial move chooses visual document edge; at an edge the move is a no-op.
 * A keyboard move reveals the caret by clamped scroll, without history push.
 * No native keyboard mapping, focus or timer. */
amdt_status amdt_viewer_bidi_step(amdt_viewer *,int direction,int extend);
/* Up/down in physical line order, preserving an exact document-space
 * preferred X across consecutive vertical moves (including short lines).
 * A horizontal move, pointer press, caret set, explicit selection or
 * successful width reflow resets that goal. Same extend/edge semantics
 * as step; no native key mapping or focus. */
amdt_status amdt_viewer_bidi_vertical(amdt_viewer *,int direction,int extend);
amdt_status amdt_viewer_bidi_select_all(amdt_viewer *);
/* The link or code block that the keyboard acts on, 0 = none; outlined when
 * rendered. Step goes to the next (1) or previous (-1) one in document order,
 * starting from the view when none is in it, going on at the other end, and
 * scrolls it into view without a history entry. A press of the pointer takes
 * the focus away; scrolling, activating and going back do not. */
uint32_t amdt_viewer_bidi_focus(const amdt_viewer *);
amdt_status amdt_viewer_bidi_focus_step(amdt_viewer *,int direction);
/* Select the word at a point of the viewport, as a double click does: the
 * run of letters, digits, '_' and non-ASCII characters around the position,
 * within one text leaf. Elsewhere the selection becomes empty. */
amdt_status amdt_viewer_bidi_select_word(amdt_viewer *,int32_t x,int32_t y);
#ifdef __cplusplus
}
#endif
#endif
