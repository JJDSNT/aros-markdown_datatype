#ifndef AMDT_SELECTION_H
#define AMDT_SELECTION_H
#include "amdt_layout.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Provisional logical UTF-8 caret. Break nodes have virtual offsets 0,1.
 * Normal text offsets must be scalar boundaries. UI providers should snap
 * these to shaped clusters. Node IDs are stable across reflow of this doc. */
typedef struct { uint32_t node, offset; } amdt_caret;
typedef struct {
    const amdt_document *document; /* borrowed, must outlive the range */
    amdt_caret start, end;         /* normalized, half-open */
} amdt_selection;

amdt_status amdt_selection_init(const amdt_document *doc, amdt_caret a,
                                amdt_caret b, amdt_selection *out);
/* From the first to the last selectable position of the document. AMDT_OK and
 * out->document == NULL if there is none. */
amdt_status amdt_selection_all(const amdt_document *doc, amdt_selection *out);
/* Validate document identity and ordered endpoints, even for caller-built ranges. */
int amdt_selection_valid(const amdt_document *doc, const amdt_selection *range);
/* Selected interval in a leaf (including virtual break offsets). */
int amdt_selection_intersects(const amdt_selection *range, uint32_t node,
                                uint32_t start, uint32_t end);
/* Copy plain semantic text in document order, not visual wrap order.
 * Ordinary whitespace collapses, explicit breaks and block separators remain,
 * cells of a row are tab-separated; semantic code bytes preserved. No markup.
 * Caller supplies an output buffer disjoint from the doc/range.
 * NULL buffer queries length; otherwise capacity must include trailing NUL.
 * On insufficient capacity return AMDT_LIMIT without writing. */
amdt_status amdt_selection_copy(const amdt_document *doc, const amdt_selection *range,
                                char *buffer, size_t capacity, size_t *length);
/* Copy the complete semantic fenced/indented code block, excluding fences
 * and info string, including semantic whitespace and terminal newline. */
amdt_status amdt_code_copy(const amdt_document *doc, uint32_t block,
                          char *buffer, size_t capacity, size_t *length);
#ifdef __cplusplus
}
#endif
#endif
