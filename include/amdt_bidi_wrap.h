#ifndef AMDT_BIDI_WRAP_H
#define AMDT_BIDI_WRAP_H
#include "amdt_bidi_shape.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Experimental bounded line fitting of ONE logical display scope. All
 * geometry uses 26.6 pixels. No native ABI or page/table layout. */
typedef enum {
    AMDT_WRAP_SOFT=1u, AMDT_WRAP_HARD=2u, AMDT_WRAP_PARAGRAPH_END=4u,
    AMDT_WRAP_OVERFLOW=8u, AMDT_WRAP_EMPTY=16u
} amdt_bidi_wrap_flags;
/* Measures of words, good for any width, kept between scopes of the same
 * fonts. A table of fixed size: a new word takes the place of an old one. */
typedef struct amdt_bidi_words amdt_bidi_words;
amdt_bidi_words *amdt_bidi_words_create(uint32_t text_bytes); /* of the document */
void amdt_bidi_words_free(amdt_bidi_words *);
typedef struct {
    uint32_t width,line_gap; /* desired advance width, gap between lines */
    uint32_t max_lines,max_probes,max_probe_bytes,max_items,max_glyphs;
    amdt_alignment alignment; /* DEFAULT = natural paragraph direction */
    int (*cancel)(void *context);
    void *cancel_context;
    /* With words, lines of plain Latin text are found by adding measures, and
     * are the same as without. With measure too, such a line has no shape:
     * amdt_bidi_wrap_shaped() tells whether all lines can be drawn. */
    amdt_bidi_words *words;
    int measure;
    const amdt_pictures *pictures; /* those of the projection, or NULL */
} amdt_bidi_wrap_options;
typedef struct {
    uint32_t paragraph,offset,length,visible_length;
    /* logical consumed length includes undrawn collapsed trailing gap
     * and/or mandatory separator, never dropped from semantic mapping */
    uint32_t y,width,ascent,descent,flags;
    uint8_t base_level;
    const amdt_bidi_shaped_line *shaped; /* NULL for an empty separator line, or only measured */
} amdt_bidi_wrapped_line;
typedef struct {
    uint32_t probes,probe_bytes,items,glyphs;
    uint32_t missing; /* clusters shown by a substitute mark */
    uint32_t measured; /* lines found by adding measures of words */
} amdt_bidi_wrap_stats;
typedef struct amdt_bidi_wrapped amdt_bidi_wrapped;

void amdt_bidi_wrap_options_init(amdt_bidi_wrap_options *options);
/* Each line is the longest legal candidate whose exact shape fits, found by
 * a few measured probes; widths are taken to grow with the text. An
 * indivisible first
 * candidate may overflow; never split graphemes/words/inline code.
 * Empty scope = zero lines. Optional budgets (nonzero, default
 * AMDT_UNLIMITED) and cancel fail
 * atomically with *out=NULL. Output owns shape plans; fonts still
 * borrowed; display needed only to translate logical positions. */
amdt_status amdt_bidi_wrap_build(const amdt_bidi_shape_analysis *analysis,
                                const amdt_bidi_shape_fonts *fonts,
                                const amdt_bidi_wrap_options *options,amdt_bidi_wrapped **out);
void amdt_bidi_wrap_free(amdt_bidi_wrapped *wrapped);
uint32_t amdt_bidi_wrap_count(const amdt_bidi_wrapped *wrapped);
uint32_t amdt_bidi_wrap_width(const amdt_bidi_wrapped *wrapped);
uint32_t amdt_bidi_wrap_height(const amdt_bidi_wrapped *wrapped);
uint32_t amdt_bidi_wrap_fit_width(const amdt_bidi_wrapped *wrapped);
/* Weak projection identity; only use while the original display is live.
 * Shape plans alone can still outlive the display. */
const amdt_display *amdt_bidi_wrap_display(const amdt_bidi_wrapped *wrapped);
/* Content-relative line origin, shared by hit geometry and raster. */
uint32_t amdt_bidi_wrap_origin(const amdt_bidi_wrapped *wrapped,uint32_t line);
const amdt_bidi_wrapped_line *amdt_bidi_wrap_get(const amdt_bidi_wrapped *wrapped,uint32_t index);
int amdt_bidi_wrap_shaped(const amdt_bidi_wrapped *wrapped);
/* Pixels a glyph of a measured line may be moved from its place. */
uint32_t amdt_bidi_wrap_moved(const amdt_bidi_wrapped *wrapped);
amdt_bidi_wrap_stats amdt_bidi_wrap_statistics(const amdt_bidi_wrapped *wrapped);
#ifdef __cplusplus
}
#endif
#endif
