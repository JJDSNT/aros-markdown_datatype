#ifndef AMDT_BIDI_SHAPE_H
#define AMDT_BIDI_SHAPE_H
#include "amdt_bidi.h"
#include "amdt_display_unicode.h"
#include "amdt_hb.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Optional line shaping proof, not yet a document reflow engine.
 * The immutable display projection must outlive the analysis. */
#define AMDT_BIDI_SHAPE_FACE_LIMIT 5u
typedef struct amdt_bidi_shape_analysis amdt_bidi_shape_analysis;
typedef struct amdt_bidi_shaped_line amdt_bidi_shaped_line;
typedef struct {
    void *context;
    /* Candidate 0 is style's primary face; subsequent indices are ordered
     * fallbacks. Return NULL for an unavailable candidate. A caller-owned
     * face cookie (e.g. matching Cairo face) may travel with glyph IDs.
     * Font/cookie objects must outlive the shaped line and drawing. */
    const amdt_hb_font *(*select)(void *context,amdt_style style,uint32_t candidate,
                                 const void **face_cookie);
    /* The host's pictures or NULL, as given to the projection, and the room of
     * a line in 26.6 pixels, to which a wider one is reduced. */
    const amdt_pictures *pictures;
    uint32_t room;
} amdt_bidi_shape_fonts;
/* What an item draws instead of its text. */
typedef enum { AMDT_SHAPED_TEXT, AMDT_SHAPED_MISSING, AMDT_SHAPED_BLANK,
               AMDT_SHAPED_PICTURE /* as wide as its advance, as high as its ascent; no face */ } amdt_shaped_substitute;
typedef struct {
    uint32_t offset,length,x; /* display UTF-8 bytes; x in 26.6 pixels */
    uint32_t script_tag,link,image;
    uint8_t level,substitute; /* amdt_shaped_substitute */
    amdt_style style;
    const void *face_cookie;
    const amdt_hb_run *run; /* owned by line, item-relative logical clusters */
} amdt_bidi_shaped_item;

amdt_status amdt_bidi_shape_analyze(const amdt_display *display,amdt_bidi_direction direction,
                                    amdt_bidi_shape_analysis **out);
void amdt_bidi_shape_analysis_free(amdt_bidi_shape_analysis *analysis);
const amdt_bidi *amdt_bidi_shape_resolved(const amdt_bidi_shape_analysis *analysis);
/* Borrowed same-scope inputs for line fitting; lifetime = analysis. */
const amdt_display *amdt_bidi_shape_display(const amdt_bidi_shape_analysis *analysis);
const unsigned char *amdt_bidi_shape_boundaries(const amdt_bidi_shape_analysis *analysis,size_t *length);
/* Caller supplies a nonempty physical line range within one resolved
 * paragraph, excluding the paragraph/mandatory line separator. Both
 * endpoints must be EGC boundaries; a directional run may still cut one.
 * Any script is accepted. Each item uses the first face that has all of it,
 * or else the first face that has each grapheme; a grapheme no face has, and
 * a control character, shows one visible mark (AMDT_SHAPED_MISSING), a tab
 * AMDT_DEFAULT_TAB_COLUMNS blank columns. Line separators inside the range and
 * a portfolio without even a question mark are RENDER_ERROR. First scalar wins
 * font/style inside a cross-style EGC; link/image ownership is retained
 * only if uniform across that EGC. Never reverse text for shaping.
 * Line owns its glyphs, independent of analysis/display lifetime. */
amdt_status amdt_bidi_shape_line(const amdt_bidi_shape_analysis *analysis,uint32_t paragraph,
                                 uint32_t offset,uint32_t length,const amdt_bidi_shape_fonts *fonts,
                                 amdt_bidi_shaped_line **out);
/* The same with a memory of the face found for each grapheme: one zeroed byte
 * per display byte, valid for one analysis and one portfolio. */
amdt_status amdt_bidi_shape_line_cached(const amdt_bidi_shape_analysis *analysis,uint32_t paragraph,
                                        uint32_t offset,uint32_t length,const amdt_bidi_shape_fonts *fonts,
                                        unsigned char *faces,amdt_bidi_shaped_line **out);
void amdt_bidi_shaped_line_free(amdt_bidi_shaped_line *line);
uint32_t amdt_bidi_shaped_count(const amdt_bidi_shaped_line *line);
const amdt_bidi_shaped_item *amdt_bidi_shaped_get(const amdt_bidi_shaped_line *line,uint32_t index);
uint32_t amdt_bidi_shaped_width(const amdt_bidi_shaped_line *line);
uint32_t amdt_bidi_shaped_ascent(const amdt_bidi_shaped_line *line);
uint32_t amdt_bidi_shaped_descent(const amdt_bidi_shaped_line *line);

#ifdef __cplusplus
}
#endif
#endif
