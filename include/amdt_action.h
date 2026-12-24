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
    uint32_t anchor;  /* a heading, the document itself for "#", or for a footnote the
                       * block to go to; AMDT_NONE otherwise */
} amdt_navigation;
/* Classify target only, not a full URI validator or native security decision.
 * External candidates: http/https/mailto; relative references need a
 * document base and host validation. Unknown/unsafe schemes blocked.
 * Simple heading slugs: ASCII lower, spaces -> hyphen, omit ASCII punctuation
 * except '-' and '_', preserve UTF-8; first duplicate wins. */
amdt_status amdt_action_navigation(const amdt_document *doc,amdt_action action,
                                  amdt_navigation *out);
/* The address of an external link as it may be handed to a program that starts
 * others: plain ASCII of RFC 3986 and no character that a shell, also inside
 * quotes, takes for its own. Everything else is percent-encoded. mailto is
 * refused with '*', '$' or '|' in it, encoded or not: mailers get its fields
 * decoded. NUL-terminated; *length is without the NUL. A NULL buffer only asks
 * for the length. AMDT_INVALID_ARGUMENT: not external, or refused; AMDT_LIMIT:
 * longer than AMDT_ADDRESS_LIMIT, or than the buffer. */
#define AMDT_ADDRESS_LIMIT 2048u
amdt_status amdt_action_address(const amdt_navigation *nav,char *buffer,size_t capacity,size_t *length);
/* The heading, or 0 for the document itself, that a target "#name" leads to in
 * this document; AMDT_NONE if no heading has that name. */
uint32_t amdt_action_heading(const amdt_document *doc,amdt_view target);
/* The AmigaDOS name of the file that a relative link leads to, from the full
 * name of its document, "Volume:drawer/file". Both are taken as text: beside a
 * file that was opened through an assign or a link is what lies beside that
 * name. "." and ".." are those of an address, and an empty part of the document's
 * name is the parent, as in AmigaDOS. Percent signs are decoded, a query is left
 * out. latin1: the letters of the target in ISO-8859-1, for a file system that has
 * them so; those of the document's name are left as they are. *fragment is the
 * "#name" at the end, length 0 if none. AMDT_INVALID_ARGUMENT: not relative, no
 * full name, above the root, or ':', '/' or a control byte inside a name;
 * AMDT_LIMIT: does not fit. */
amdt_status amdt_action_path(const amdt_navigation *nav,const char *document,int latin1,
                             char *out,size_t capacity,amdt_view *fragment);
/* Why a followed link leads nowhere, for the user; NULL if it does lead. */
const char *amdt_action_refusal(const amdt_navigation *nav);
/* What activating a link or a code block does, in one line of ISO-8859-1: the
 * target as written after "Link: ", or that the code is copied. Cut to fit, NUL-terminated;
 * returns its length, 0 for anything else. */
size_t amdt_action_describe(const amdt_document *doc,uint32_t node,char *out,size_t capacity);
/* Resolve the logical Y of an anchor on the current layout; reflow-safe. */
int amdt_action_anchor_y(const amdt_layout *layout,const amdt_navigation *nav,uint32_t *y);
#ifdef __cplusplus
}
#endif
#endif
