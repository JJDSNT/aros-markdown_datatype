#ifndef AMDT_ACTION_H
#define AMDT_ACTION_H
#include "amdt_selection.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Read-only UI intent, never an OS operation. Document must outlive actions. */
typedef enum { AMDT_ACTION_NONE, AMDT_ACTION_COPY_CODE, AMDT_ACTION_LINK } amdt_action_kind;
typedef struct {
    const amdt_document *document;
    uint32_t node;
    amdt_action_kind kind;
} amdt_action;

/* Exact hit (unlike selection caret snapping). Header button and link
 * fragments only. All coordinates are document layout units. */
amdt_action amdt_action_at(const amdt_layout *layout,uint32_t x,uint32_t y);
/* Keyboard/menu/accessibility callers can obtain the same intent by node. */
amdt_action amdt_action_for_node(const amdt_document *doc,uint32_t node);
/* Resolve a click only when press/release hit the same intent. Native caller
 * must report any intervening drag or cancellation, and reset on reflow. */
amdt_action amdt_action_click(amdt_action pressed,amdt_action released,int dragged);
amdt_status amdt_action_copy_code(const amdt_document *doc,amdt_action action,
                                 char *buffer,size_t capacity,size_t *length);

typedef enum {
    AMDT_NAV_BLOCKED, AMDT_NAV_ANCHOR, AMDT_NAV_MISSING_ANCHOR,
    AMDT_NAV_EXTERNAL, AMDT_NAV_RELATIVE
} amdt_navigation_kind;
typedef struct {
    amdt_navigation_kind kind;
    const amdt_document *document; /* borrowed; validate against current layout */
    amdt_view target; /* borrowed semantic link target; never auto-opened */
    uint32_t anchor;  /* heading ID or document root for #, AMDT_NONE otherwise */
} amdt_navigation;
/* Classify target only, not a full URI validator or native security decision.
 * External candidates: http/https/mailto; relative references need a
 * document base and host validation. Unknown/unsafe schemes blocked.
 * Simple heading slugs: ASCII lower, spaces -> hyphen, omit ASCII punctuation
 * except '-' and '_', preserve UTF-8; first duplicate wins. */
amdt_status amdt_action_navigation(const amdt_document *doc,amdt_action action,
                                  amdt_navigation *out);
/* Resolve the logical Y of an anchor on the current layout; reflow-safe. */
int amdt_action_anchor_y(const amdt_layout *layout,const amdt_navigation *nav,uint32_t *y);
#ifdef __cplusplus
}
#endif
#endif
