#ifndef AMDT_TEXTROWS_H
#define AMDT_TEXTROWS_H
#include "amdt.h"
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
/* The same conversion for plain text, keeping line feeds and tabs. The
 * output can have 4 bytes for 3 of the input: give it 2 * length. Returns
 * its length. */
size_t amdt_text_latin1(const char *utf8, size_t length, char *out);

#ifdef __cplusplus
}
#endif
#endif
