#ifndef AMDT_HB_H
#define AMDT_HB_H

/* Optional HarfBuzz/OpenType adapter. The default portable core does not link
 * HarfBuzz. No HarfBuzz, FreeType, Cairo or OS types are exposed here. */
#include "amdt_layout.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct amdt_hb_font amdt_hb_font;
typedef enum { AMDT_HB_AUTO, AMDT_HB_LTR, AMDT_HB_RTL } amdt_hb_direction;

enum { AMDT_HB_UNSAFE_BREAK = 1u };

typedef struct {
    uint32_t glyph, cluster; /* font-relative glyph ID; UTF-8 byte offset in run */
    int32_t x_advance, y_advance, x_offset, y_offset; /* 26.6 pixels, Y up */
    uint32_t flags;
} amdt_hb_glyph;

typedef struct {
    amdt_hb_glyph *glyphs; /* owned by run; release with amdt_hb_run_free */
    uint32_t count, ascent, descent, missing;
    int64_t x_advance;
    amdt_hb_direction direction;
} amdt_hb_run;

/* Font bytes are copied. face_index selects a face in TTC/OTC fonts.
 * pixel_size is integral; all shaped coordinates use 1/64 pixel units.
 * Input limited to 64 MiB; size 1..512 pixels. No file I/O or discovery. */
amdt_status amdt_hb_font_create(const void *bytes, size_t length, uint32_t face_index,
                                uint32_t pixel_size, amdt_hb_font **out);
/* The same face at another size: nothing is copied, the face is shared and
 * stays while any font made from it does. */
amdt_status amdt_hb_font_derive(const amdt_hb_font *base, uint32_t pixel_size, amdt_hb_font **out);
/* Whether the face has a glyph for the character, and layout tables. */
int amdt_hb_font_has(const amdt_hb_font *font, uint32_t codepoint);
void amdt_hb_font_free(amdt_hb_font *font);
/* Horizontal font metrics, in 26.6 units. Both outputs required. */
amdt_status amdt_hb_font_metrics(const amdt_hb_font *font,uint32_t *ascent,uint32_t *descent);

/* Advance of each character below AMDT_HB_ADVANCES by itself, in 26.6 units;
 * 0 when the font has none or the character is not drawn. Made with the font
 * and never changed. Kerning and ligatures make shaped text differ. */
#define AMDT_HB_ADVANCES 0x180u
const uint16_t *amdt_hb_font_advances(const amdt_hb_font *font);

/* Shape a single script/direction span (not a bidi paragraph). AUTO guesses
 * properties with HarfBuzz. Explicit direction may be useful for neutrals.
 * Max input AMDT_SPAN_LIMIT; invalid UTF-8 is rejected.
 * Result is in HarfBuzz glyph order, with logical UTF-8 cluster offsets.
 * Glyph ID zero is reported in missing; no automatic fallback.
 * On failure *out is NULL. Font must remain alive while glyph IDs are used. */
amdt_status amdt_hb_shape(const amdt_hb_font *font, const char *utf8, size_t length,
                          amdt_hb_direction direction, amdt_hb_run **out);
/* Shape one nonempty item with logical pre/post context from the same
 * directional line run. script_tag is the ISO 15924 four-letter tag
 * packed in big-endian character order (e.g. 0x41726162 for Arab), not
 * a machine-endian byte representation. Clusters are ITEM-relative.
 * Direction must be explicit. No context from another visual line. */
amdt_status amdt_hb_shape_range(const amdt_hb_font *font,const char *context,size_t context_length,
                                uint32_t offset,uint32_t length,amdt_hb_direction direction,
                                uint32_t script_tag,amdt_hb_run **out);
/* One glyph of a single-glyph run repeated for every given cluster (visual
 * order, so descending for RTL), each with the same advance in 26.6 pixels.
 * For visible substitutes of text that no font can draw. */
amdt_status amdt_hb_run_repeat(const amdt_hb_run *unit,const uint32_t *clusters,uint32_t count,
                               uint32_t advance,amdt_hb_direction direction,amdt_hb_run **out);
void amdt_hb_run_free(amdt_hb_run *run);

/* Recognize the existing conservative single-script LTR profile. */
int amdt_hb_single_ltr_span(const char *utf8,size_t length);
/* Recognize one Han, Hiragana or Katakana script with Common/Inherited
 * characters under the conservative LTR validation. Mixed scripts fail. */
int amdt_hb_cjk_span(const char *utf8,size_t length);

/* Shape the conservative measured LTR profile: one script, no directional
 * controls, tabs or line breaks. Missing glyphs are reported, not hidden,
 * so a font-portfolio caller can retry the entire span on another face.
 * On success advance fits uint32_t, otherwise *out=NULL. */
amdt_status amdt_hb_shape_ltr_span(const amdt_hb_font *font,const char *utf8,
                                  size_t length,amdt_hb_run **out);

/* Initial real-font layout seam. Caller selects a borrowed font by style.
 * Shape the ENTIRE supplied span as one indivisible measured unit. Reject
 * RTL, mixed-script spans, directional controls and missing glyphs rather
 * than pretending to implement bidi/fallback.
 * A long span can overflow: do not split shaped runs without reshaping.
 * Width, ascent and descent options must also be in 1/64 pixel units. */
typedef struct {
    void *context;
    const amdt_hb_font *(*select)(void *context, amdt_style style);
} amdt_hb_measure_context;
int amdt_hb_measure(void *context, const char *utf8, size_t available,
                    amdt_style style, amdt_metrics *metrics);

#ifdef __cplusplus
}
#endif
#endif
