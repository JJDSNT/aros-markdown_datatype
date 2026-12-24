#ifndef AMDT_TEXTROWS_H
#define AMDT_TEXTROWS_H
#include "amdt_selection.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Documents as rows of single-byte text runs, for text-only hosts with one
 * font and a fixed row height (the native text.datatype superclass). Output
 * text is ISO-8859-1; characters outside it get a short ASCII equivalent
 * or '?'. No graphics or OS dependency. */
enum { AMDT_RUN_BOLD = 1u, AMDT_RUN_ITALIC = 2u, AMDT_RUN_UNDERLINE = 4u, AMDT_RUN_LINK = 8u };
#define AMDT_TEXTROWS_MAX_X 65535u /* the native line structure is 16-bit */

typedef struct {
    uint32_t text, length; /* range in amdt_textrows.text */
    uint32_t x, width;     /* layout units; x + width <= AMDT_TEXTROWS_MAX_X */
    uint32_t style;
    int last;              /* last run of its row; every row has one */
    uint32_t row;          /* its row, from 0 */
    uint32_t block;        /* the block of its line: a heading for anchors; AMDT_NONE between blocks */
    uint32_t link;         /* the link node it belongs to, or AMDT_NONE; runs of two links never merge */
} amdt_textrun;

typedef struct {
    amdt_textrun *runs;
    char *text;
    uint32_t run_count, text_length, rows, width;
} amdt_textrows;

typedef struct {
    uint32_t width;            /* wrap width, raised to eight digits' width */
    uint32_t height, baseline; /* font cell; 0 < baseline < height */
    const uint16_t *advance;   /* 256 advances, indexed by output byte */
    int (*cancel)(void *context);
    void *cancel_context;
} amdt_textrows_options;

/* Parse a file for display: skips a UTF-8 BOM and reads text that is not
 * UTF-8 as ISO-8859-1. Data with NUL bytes, or not UTF-8 and with control
 * characters, is not text: AMDT_INVALID_UTF8. */
amdt_status amdt_text_parse(const void *bytes, size_t length, amdt_document **out);
/* On failure *out is zeroed. The result does not refer to the document. */
amdt_status amdt_textrows_build(const amdt_document *doc, const amdt_textrows_options *options,
                                amdt_textrows *out);
void amdt_textrows_free(amdt_textrows *rows);
/* What of the document the text from byte first_at of run first_run up to byte
 * last_at of run last_run stands for. A tab is no byte of the rows but a gap
 * before a run: it belongs to what is before that run, and at the start of the
 * first row only to a range of several rows. `rows`
 * was built from doc with the same options; that is compared, and gives
 * AMDT_INVALID_ARGUMENT if not so. Makes the rows again up to there, so that
 * they need no memory for this. out->document is NULL if the bytes are only
 * marks and rules, which are not text of the document. */
amdt_status amdt_textrows_locate(const amdt_document *doc, const amdt_textrows_options *options,
                                 const amdt_textrows *rows,
                                 uint32_t first_run, uint32_t first_at,
                                 uint32_t last_run, uint32_t last_at, amdt_selection *out);
/* The other way round: the bytes of the text that stand for a range of the
 * document, in parts, as wrapped table cells lie between each other. What does
 * not fit in `capacity` is left out; *count is what was given. */
typedef struct { uint32_t first, end; } amdt_textpart;
amdt_status amdt_textrows_parts(const amdt_document *doc, const amdt_textrows_options *options,
                                const amdt_selection *range, amdt_textpart *parts, uint32_t capacity, uint32_t *count);
/* Links of the rows, by their node. Each returns 1, or 0 if there is none.
 * next: the link after (dir > 0) or before (dir < 0) `from` in the order of the
 * document, round past the ends; with from == AMDT_NONE, the first one with a
 * part at or below row `top`, or the last one with a part at or above row
 * `bottom`, else round from the other end. */
int amdt_textrows_next_link(const amdt_textrows *rows, uint32_t from, int dir,
                            uint32_t top, uint32_t bottom, uint32_t *link);
/* The link under a point: row, and x in layout units. */
int amdt_textrows_link_at(const amdt_textrows *rows, uint32_t row, uint32_t x, uint32_t *link);
/* Where a link is: its first and last row, and what its parts span in x. */
typedef struct { uint32_t first, last, x, width; } amdt_textbox;
int amdt_textrows_link_box(const amdt_textrows *rows, uint32_t link, amdt_textbox *box);
/* The row a heading starts on, for amdt_navigation.anchor; 0 for the
 * document itself. Returns 0 if the rows have no such heading. */
int amdt_textrows_anchor_row(const amdt_textrows *rows, uint32_t anchor, uint32_t *row);
/* The row of `after` that shows what `row` of `before` did, two sets of rows
 * of one document: the same block, and in it the same row if it has so many. */
uint32_t amdt_textrows_same_row(const amdt_textrows *before, uint32_t row, const amdt_textrows *after);

/* One character of valid UTF-8 as the 0 to 4 bytes that stand for it. Returns
 * its length. */
size_t amdt_text_unit(const char *utf8, size_t length, char bytes[4], size_t *count);
/* The same conversion for plain text, keeping line feeds and tabs. The
 * output can have 4 bytes for 3 of the input: give it 2 * length. Returns
 * its length. */
size_t amdt_text_latin1(const char *utf8, size_t length, char *out);
/* The characters of the document that this conversion shows as '?' though they
 * are none. */
uint32_t amdt_text_missing(const amdt_document *doc);

#ifdef __cplusplus
}
#endif
#endif
