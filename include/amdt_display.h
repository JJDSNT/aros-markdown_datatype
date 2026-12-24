#ifndef AMDT_DISPLAY_H
#define AMDT_DISPLAY_H
#include "amdt_picture.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Width-independent logical display projection of one prose block.
 * Valid scopes: paragraph, heading, table cell/header, or one explicit
 * direct inline group of a tight list item. One cell is its own scope. Code/HTML blocks, markers, geometry
 * and generated decorations are not projected. No reordered visual text.
 * Offsets are semantic UTF-8, NOT raw Markdown source offsets. */
enum {
    AMDT_DISPLAY_SPACE=1u,   /* collapsed whitespace; possibly many leaves */
    AMDT_DISPLAY_HARD=2u,    /* structural Markdown hard break -> LF */
    AMDT_DISPLAY_LITERAL=4u, /* inline code bytes, including literal tabs */
    AMDT_DISPLAY_PICTURE=8u  /* U+FFFC in the place of all of an alternative text */
};
typedef enum { AMDT_DISPLAY_BEFORE, AMDT_DISPLAY_AFTER } amdt_display_affinity;

typedef struct {
    uint32_t offset,length;  /* display UTF-8 byte range, length > 0 */
    amdt_caret start,end;    /* semantic half-open range */
    amdt_style style;
    uint32_t link,image,flags;
} amdt_display_run;

typedef struct {
    /* nonzero; max_bytes <= AMDT_SPAN_LIMIT, which is its default */
    uint32_t max_bytes,max_runs,max_input_bytes,max_nodes;
    int (*cancel)(void *context); /* cooperative during projection construction */
    void *cancel_context;
    amdt_allocator allocator; /* context must outlive the projection */
    const amdt_pictures *pictures; /* NULL: alternative texts */
} amdt_display_options;

typedef struct amdt_display amdt_display;
void amdt_display_options_init(amdt_display_options *options);
/* On failure *out=NULL. Borrows immutable document. NULL options use defaults.
 * Leading/trailing prose gaps (including around hard breaks) are omitted;
 * internal ASCII whitespace + soft-break sequences collapse into one space.
 * Inline code remains literal; non-ASCII spaces are not collapsed. */
amdt_status amdt_display_build(const amdt_document *doc,uint32_t block,
                              const amdt_display_options *options,amdt_display **out);
/* Tight MD4C list items may contain multiple separated direct inline
 * groups. Enumerate starts in sibling order (previous=AMDT_NONE first).
 * Nested blocks/list items are never included in a group. Returns NONE
 * for exhaustion or invalid arguments. Build requires a group start. */
uint32_t amdt_display_next_group(const amdt_document *doc,uint32_t list_item,uint32_t previous);
amdt_status amdt_display_build_group(const amdt_document *doc,uint32_t list_item,uint32_t first_child,
                                    const amdt_display_options *options,amdt_display **out);
void amdt_display_free(amdt_display *display);
const amdt_document *amdt_display_document(const amdt_display *display);
uint32_t amdt_display_block(const amdt_display *display);
uint32_t amdt_display_group(const amdt_display *display); /* first child, or NONE for normal blocks */
amdt_view amdt_display_text(const amdt_display *display);
uint32_t amdt_display_run_count(const amdt_display *display);
const amdt_display_run *amdt_display_get_run(const amdt_display *display,uint32_t index);

/* Translate a display scalar boundary to a semantic caret. At a boundary
 * shared by two runs, BEFORE selects the previous run's end and AFTER the
 * next run's start. At document edges only the available side is used.
 * Empty projection has no display caret. Output unchanged on failure. */
amdt_status amdt_display_to_semantic(const amdt_display *display,uint32_t offset,
                                     amdt_display_affinity affinity,amdt_caret *out);
/* Translate a semantic scalar boundary belonging to this scope. Within a
 * collapsed interval, BEFORE maps to its start and AFTER to its end; exact
 * endpoints map exactly. Omitted leading/trailing gaps map to adjacent
 * display boundaries (0 for empty projection). Output unchanged on failure. */
amdt_status amdt_display_from_semantic(const amdt_display *display,amdt_caret caret,
                                       amdt_display_affinity affinity,uint32_t *out);
/* Nonempty display interval -> a logical selection, not a raw source range.
 * Uses AFTER at start and BEFORE at end; empty interval uses one AFTER caret.
 * Endpoints must be scalar boundaries. Output unchanged on failure. */
amdt_status amdt_display_selection(const amdt_display *display,uint32_t start,uint32_t end,
                                   amdt_selection *out);
#ifdef __cplusplus
}
#endif
#endif
