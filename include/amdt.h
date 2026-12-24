#ifndef AMDT_H
#define AMDT_H

/* Portable Markdown document model. Provisional internal C API, not an AROS ABI.
 * Published documents are immutable; all views remain valid until amdt_free().
 * Strings and source are explicit-length UTF-8, not necessarily NUL-terminated. */
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AMDT_NONE UINT32_MAX
/* Budgets bound work on request. Their defaults set no ceiling on document
 * size: memory (AMDT_OUT_OF_MEMORY, nothing partial) and cancellation do. */
#define AMDT_UNLIMITED UINT32_MAX
/* Longest single paragraph or line. Not a policy: below it every per-byte
 * array of the layout code fits a 32-bit size_t and 32-bit indices. */
#define AMDT_SPAN_LIMIT (32u*1024u*1024u)

typedef enum {
    AMDT_OK, AMDT_INVALID_ARGUMENT, AMDT_INVALID_UTF8, AMDT_LIMIT,
    AMDT_OUT_OF_MEMORY, AMDT_CANCELLED, AMDT_PARSER_ERROR, AMDT_RENDER_ERROR
} amdt_status;

typedef enum {
    AMDT_DOCUMENT, AMDT_QUOTE, AMDT_UNORDERED_LIST, AMDT_ORDERED_LIST,
    AMDT_LIST_ITEM, AMDT_RULE, AMDT_HEADING, AMDT_CODE_BLOCK, AMDT_HTML_BLOCK,
    AMDT_PARAGRAPH, AMDT_TABLE, AMDT_TABLE_HEAD, AMDT_TABLE_BODY,
    AMDT_TABLE_ROW, AMDT_TABLE_HEADER, AMDT_TABLE_CELL,
    AMDT_EMPHASIS, AMDT_STRONG, AMDT_LINK, AMDT_IMAGE, AMDT_INLINE_CODE,
    AMDT_STRIKE, AMDT_TEXT, AMDT_CODE_TEXT, AMDT_HTML_TEXT,
    AMDT_SOFT_BREAK, AMDT_HARD_BREAK
} amdt_kind;

typedef enum {
    AMDT_ALIGN_DEFAULT, AMDT_ALIGN_LEFT, AMDT_ALIGN_CENTER, AMDT_ALIGN_RIGHT
} amdt_alignment;

typedef enum { AMDT_NOT_TASK, AMDT_TASK_OPEN, AMDT_TASK_CHECKED } amdt_task;

/* Offsets within the document's immutable string arena, not source positions. */
typedef struct { uint32_t offset, length; } amdt_slice;
typedef struct { const char *data; size_t length; } amdt_view;

typedef struct {
    amdt_kind kind;
    uint32_t parent, first_child, last_child, next_sibling;
    amdt_slice text;        /* AMDT_TEXT, AMDT_CODE_TEXT, AMDT_HTML_TEXT */
    amdt_slice target;      /* LINK href, IMAGE src, CODE_BLOCK language */
    amdt_slice title;       /* LINK/IMAGE title */
    amdt_slice info;        /* CODE_BLOCK full info string */
    uint32_t heading_level, ordered_start, table_columns, head_rows, body_rows;
    uint32_t task_source_offset; /* byte offset in original input; AMDT_NONE otherwise */
    amdt_alignment alignment;
    amdt_task task;
    unsigned char marker;   /* list bullet/delimiter or code fence, zero if absent */
    unsigned char tight, autolink;
    unsigned char footnote; /* LINK that the parser made: a mark or a way back */
    uint32_t leads_to;      /* for that: the text block or table row to go to, or AMDT_NONE */
} amdt_node;

typedef struct amdt_document amdt_document;

/* Custom allocator affects the model, source and builder stack, not MD4C's
 * internal allocations. All three callbacks must be supplied together.
 * Context must remain valid until the parsed document is disposed. */
typedef struct {
    void *context;
    void *(*allocate)(void *context, size_t size);
    void *(*resize)(void *context, void *ptr, size_t size);
    void (*release)(void *context, void *ptr);
} amdt_allocator;

typedef struct {
    size_t max_source_bytes;
    uint32_t max_nodes, max_depth, max_text_bytes;
    int gfm;                        /* 0 CommonMark, 1 selected GFM extensions */
    /* 1: footnotes, which neither specification has. A mark [^name] is a LINK
     * with the number of its note, "[1]", as its text. The notes that have a mark
     * are the items of an ORDERED_LIST behind a RULE at the end of the document,
     * each with a LINK "^" at its end for every mark that led there. */
    int footnotes;
    int (*cancel)(void *context);   /* optional cooperative cancellation */
    void *cancel_context;
    amdt_allocator allocator;
} amdt_options;

void amdt_options_init(amdt_options *options);
amdt_status amdt_parse(const void *bytes, size_t length,
                       const amdt_options *options, amdt_document **out);
void amdt_free(amdt_document *doc);
uint32_t amdt_node_count(const amdt_document *doc);
const amdt_node *amdt_get_node(const amdt_document *doc, uint32_t index);
amdt_view amdt_source(const amdt_document *doc);
amdt_view amdt_string(const amdt_document *doc, amdt_slice slice);
const char *amdt_status_name(amdt_status status);
const char *amdt_kind_name(amdt_kind kind);

#ifdef __cplusplus
}
#endif
#endif
