#ifndef AMDT_BIDI_H
#define AMDT_BIDI_H
#include "amdt_display.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Optional UAX #9 provider; internal API, not an AROS ABI. Built with
 * AMDT_WITHOUT_BIDI it needs no library, and everything has level 0.
 * Native-endian UTF-32 is private; public positions are logical UTF-8 bytes.
 * A single analysis is confined to its owner task. No mutable global cache. */
typedef enum {
    AMDT_BIDI_AUTO_LTR, AMDT_BIDI_AUTO_RTL, AMDT_BIDI_LTR, AMDT_BIDI_RTL
} amdt_bidi_direction;
typedef struct amdt_bidi amdt_bidi;
typedef struct amdt_bidi_line amdt_bidi_line;
typedef struct {
    uint32_t offset,length,first_scalar,scalar_count,separator_bytes;
    uint8_t base_level;
} amdt_bidi_paragraph;
typedef struct {
    uint32_t offset,length;
    uint8_t level; /* before line-specific L1 */
    uint8_t removed; /* X9: excluded from conformance visual ordering */
} amdt_bidi_scalar;
typedef struct {
    uint32_t offset,length,first_scalar,scalar_count;
    uint8_t level; /* after line-specific L1; odd=RTL, even=LTR */
} amdt_bidi_run;

/* Owns the decoded input and byte map. Empty input has zero paragraphs.
 * Rejects malformed UTF-8 and bounds work. On failure *out=NULL. */
amdt_status amdt_bidi_build(const char *utf8,size_t length,amdt_bidi_direction direction,amdt_bidi **out);
amdt_status amdt_bidi_build_display(const amdt_display *display,amdt_bidi_direction direction,amdt_bidi **out);
void amdt_bidi_free(amdt_bidi *analysis);
/* The text cannot have any level but 0. */
int amdt_bidi_plain(const amdt_bidi *);
uint32_t amdt_bidi_paragraph_count(const amdt_bidi *analysis);
uint32_t amdt_bidi_scalar_count(const amdt_bidi *analysis);
const amdt_bidi_paragraph *amdt_bidi_get_paragraph(const amdt_bidi *analysis,uint32_t index);
const amdt_bidi_scalar *amdt_bidi_get_scalar(const amdt_bidi *analysis,uint32_t index);

/* Nonempty line range within one paragraph; endpoints must be scalar
 * boundaries. Caller must additionally require grapheme boundaries when
 * wrapping text. Runs are in L2 visual order, with LOGICAL byte ranges.
 * Never reverse UTF-8 bytes or feed reversed text to a shaping engine.
 * X9 controls remain in ranges for mapping; do not give them independent
 * visible glyphs or carets. Line result is independent of analysis lifetime. */
amdt_status amdt_bidi_build_line(const amdt_bidi *analysis,uint32_t paragraph,
                                 uint32_t offset,uint32_t length,amdt_bidi_line **out);
void amdt_bidi_line_free(amdt_bidi_line *line);
uint32_t amdt_bidi_run_count(const amdt_bidi_line *line);
const amdt_bidi_run *amdt_bidi_get_run(const amdt_bidi_line *line,uint32_t index);

#ifdef __cplusplus
}
#endif
#endif
