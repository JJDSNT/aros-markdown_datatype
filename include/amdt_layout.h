#ifndef AMDT_LAYOUT_H
#define AMDT_LAYOUT_H

#include "amdt.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Internal headless layout interface. Coordinates are nonnegative integer
 * backend units, not necessarily pixels. Document must outlive its layouts. */
enum {
    AMDT_STYLE_EMPHASIS = 1u << 0, AMDT_STYLE_STRONG = 1u << 1,
    AMDT_STYLE_CODE = 1u << 2, AMDT_STYLE_STRIKE = 1u << 3,
    AMDT_STYLE_LINK = 1u << 4, AMDT_STYLE_IMAGE_ALT = 1u << 5,
    AMDT_STYLE_LITERAL_HTML = 1u << 6
};

typedef struct {
    uint32_t flags, heading_level;
} amdt_style;

typedef struct {
    size_t bytes; /* complete UTF-8 unit(s), never zero or a partial scalar */
    uint32_t advance, ascent, descent;
} amdt_metrics;

/* Measure the first indivisible unit in a UTF-8 span, with the given style.
 * Return nonzero on success. The span ends at the next ASCII whitespace in
 * ordinary prose, at a literal newline in preformatted blocks, or at the
 * end of a literal inline-code leaf. Internal style
 * boundaries also end spans. The provider decides cluster size; it must be
 * deterministic, consume a complete unit and avoid retaining pointers.
 * No default byte-width or font implementation is supplied. */
typedef int (*amdt_measure_fn)(void *context, const char *utf8,
                                size_t available, amdt_style style,
                                amdt_metrics *metrics);

/* Optional, for fonts in which the advance of a text is the sum of its units:
 * measure a whole span at once (metrics->bytes = length). Words then become
 * one fragment and are divided into units only where they do not fit; with
 * `merge` the spaces between them join it as well; and the
 * columns of a table are not made narrower than their longest word as long as
 * there is room. */
typedef int (*amdt_span_fn)(void *context, const char *utf8, size_t length,
                            amdt_style style, amdt_metrics *metrics);

/* Optional soft-break provider, called once per ASCII-whitespace-delimited
 * ordinary prose span within a semantic leaf. Zero/one output per byte:
 * 1 marks a permitted break AFTER that byte; final byte must be zero.
 * The provider must preserve graphemes and shaping safety. No callback
 * for literal/code spans. No full paragraph bidi or hard break semantics. */
typedef amdt_status (*amdt_break_fn)(void *context,const char *utf8,
                                    size_t length,amdt_style style,
                                    unsigned char *break_after);
/* Optional: the space between two blocks that follow each other, instead of
 * block_gap. `previous` is the block of the last line, which for a table is a
 * row; `block` that of the next one, or a table. */
typedef uint32_t (*amdt_gap_fn)(void *context,const amdt_document *document,uint32_t previous,uint32_t block);
/* Optional: the size of the picture of an IMAGE node in a line with this room.
 * 0 = none: its alternative text. */
typedef int (*amdt_picture_fn)(void *context,uint32_t image,uint32_t room,uint32_t *width,uint32_t *height);
#define AMDT_LAYOUT_BREAK_LIMIT (64u*1024u)
#define AMDT_DEFAULT_TAB_COLUMNS 4u

typedef struct {
    uint32_t width, indent, block_gap, min_ascent, min_descent;
    uint32_t max_lines, max_fragments, max_extent;
    uint32_t table_padding, max_table_columns, max_table_cells;
    uint32_t code_header_height, code_action_width; /* both zero = no header, otherwise layout units */
    uint32_t tab_columns; /* 1..64 measured spaces, default 4 */
    uint32_t origin_y;    /* height at which the first line goes */
    int merge;            /* join neighbouring units of a line in one fragment */
    amdt_measure_fn measure;
    amdt_span_fn span; /* same context */
    void *measure_context;
    amdt_break_fn breaks;
    void *break_context;
    amdt_gap_fn gap;
    void *gap_context;
    amdt_picture_fn picture;
    void *picture_context;
    int (*cancel)(void *context);
    void *cancel_context;
    amdt_allocator allocator;
} amdt_layout_options;

enum { AMDT_FRAGMENT_SPACE = 1u, AMDT_FRAGMENT_TAB = 2u, /* tab: blank advance, original byte retained */
       AMDT_FRAGMENT_PICTURE = 4u }; /* advance * ascent large, for amdt_picture_range(); node, offset: its start */
enum { AMDT_LINE_OVERFLOW = 1u, AMDT_LINE_TABLE = 2u, AMDT_LINE_CODE_HEADER = 4u }; /* table band may overflow */
enum { AMDT_CELL_HEADER = 1u };

typedef struct {
    uint32_t node, offset, length; /* node text offset/length; soft break: 0,0 */
    uint32_t x, advance, ascent, descent;
    uint32_t link, image; /* semantic IDs or AMDT_NONE: never activated here */
    uint32_t cell; /* layout cell-box index or AMDT_NONE */
    uint32_t flags;
    amdt_style style;
} amdt_fragment;

typedef struct {
    uint32_t block, first_fragment, fragment_count;
    uint32_t x, y, width, ascent, descent, flags;
    uint32_t item, ordinal; /* first line of list item, if any; ordinal 0 for bullets */
    uint32_t quote_depth;
    uint32_t action_width; /* copy-control width at right edge of code header */
} amdt_line;

typedef struct {
    uint32_t table, row, node, column;
    uint32_t x, y, width, height, flags;
    amdt_alignment alignment;
} amdt_cell_box;

typedef struct amdt_layout amdt_layout;

void amdt_layout_options_init(amdt_layout_options *options);
/* On every failure *out is NULL; prior layouts are untouched. Invalid provider
 * results (including split UTF-8 scalars) return AMDT_INVALID_ARGUMENT. */
amdt_status amdt_layout_build(const amdt_document *document,
                              const amdt_layout_options *options,
                              amdt_layout **out);
/* Build exactly one code/HTML block in the original document, with local
 * origin and original semantic node IDs. No synthetic document or reparse. */
amdt_status amdt_layout_build_literal(const amdt_document *document,uint32_t block,
                                      const amdt_layout_options *options,amdt_layout **out);
/* One subtree, as the document build would lay it out at origin_y. */
amdt_status amdt_layout_build_subtree(const amdt_document *document,uint32_t root,
                                      const amdt_layout_options *options,amdt_layout **out);
void amdt_layout_free(amdt_layout *layout);
/* Give back what its arrays have to spare, for one that is kept. */
void amdt_layout_trim(amdt_layout *layout);
const amdt_document *amdt_layout_document(const amdt_layout *layout);
uint32_t amdt_layout_line_count(const amdt_layout *layout);
uint32_t amdt_layout_fragment_count(const amdt_layout *layout);
uint32_t amdt_layout_cell_count(const amdt_layout *layout);
const amdt_cell_box *amdt_layout_cell(const amdt_layout *layout, uint32_t index);
uint32_t amdt_layout_width(const amdt_layout *layout); /* actual rightmost advance/table box edge */
uint32_t amdt_layout_height(const amdt_layout *layout);
/* Did nothing have to give way to the width? Then every width that is not less
 * than amdt_layout_width() gives this same layout. */
int amdt_layout_free_of_width(const amdt_layout *layout);
const amdt_line *amdt_layout_line(const amdt_layout *layout, uint32_t index);
const amdt_fragment *amdt_layout_fragment(const amdt_layout *layout, uint32_t index);
/* Advance-box hit test in line/band order, not glyph ink or bidi hit testing.
 * Table bands contain visual left-to-right cell fragments, not source order.
 * Returns fragment index or AMDT_NONE for gaps, zero-width units, etc. */
uint32_t amdt_layout_hit(const amdt_layout *layout, uint32_t x, uint32_t y);

#ifdef __cplusplus
}
#endif
#endif
