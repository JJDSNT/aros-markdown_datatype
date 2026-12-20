#ifndef AMDT_CAIRO_H
#define AMDT_CAIRO_H

/* Optional serialized renderer proof. No Cairo or FreeType types are exposed.
 * The default portable core still does not link graphics dependencies. */
#include "amdt_action.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct amdt_cairo_font amdt_cairo_font;
typedef struct amdt_cairo_page amdt_cairo_page;
typedef struct amdt_cairo_bitmap amdt_cairo_bitmap;

#define AMDT_CAIRO_FALLBACK_LIMIT 4u
typedef struct amdt_cairo_fonts amdt_cairo_fonts;
struct amdt_cairo_fonts {
    const amdt_cairo_font *regular, *bold, *italic, *bold_italic, *mono;
    const amdt_cairo_font *headings[6];
    /* Optional ordered faces, explicitly initialized by caller. Retry a
     * complete single-script LTR span only on missing glyphs; do not split
     * clusters or reinterpret direction. Fallback face size/style as supplied. */
    const amdt_cairo_font *fallbacks[AMDT_CAIRO_FALLBACK_LIMIT];
    /* Optional, in place of fallbacks[i]: a whole family, from which the face
     * of the same style and size is taken as for the primary (bold, italic,
     * code, headings); what it lacks falls back to its regular. Borrowed like
     * the faces; a family has no fallbacks of its own. */
    const amdt_cairo_fonts *fallback_families[AMDT_CAIRO_FALLBACK_LIMIT];
};

/* Copy bytes for both HarfBuzz and FreeType. The same scalable face and
 * integer pixel size supply measurement and drawing. No file/font discovery. */
amdt_status amdt_cairo_font_create(const void *bytes, size_t length, uint32_t face_index,
                                  uint32_t pixel_size, amdt_cairo_font **out);
/* The same face at another size, sharing its bytes and face: for headings and
 * for faces of a family that are wanted at several sizes. */
amdt_status amdt_cairo_font_derive(const amdt_cairo_font *base, uint32_t pixel_size,
                                   amdt_cairo_font **out);
/* Whether the face has a glyph for the character. */
int amdt_cairo_font_has(const amdt_cairo_font *font, uint32_t codepoint);
void amdt_cairo_font_free(amdt_cairo_font *font);

/* Borrow doc and fonts until page_free. Fonts are immutable pairs;
 * regular is required, missing variants use regular/bold as applicable.
 * The portfolio is copied; the font objects themselves stay borrowed.
 * Width is outer page width in pixels, 1..4096. The content inset is
 * min(12, width/4) pixels. Returned layout uses content-relative 1/64-pixel units.
 * Default: conservative single-script LTR spans. With the optional Unicode
 * adapter, restricted mixed LTR scripts can be itemized at grapheme
 * boundaries and shaped with their own faces. Missing glyphs may be
 * covered by an explicitly provided fallback face; otherwise fail. No bidi. */
amdt_status amdt_cairo_page_build(const amdt_document *doc, const amdt_cairo_fonts *fonts,
                                 uint32_t width, amdt_cairo_page **out);
void amdt_cairo_page_free(amdt_cairo_page *page);
const amdt_layout *amdt_cairo_page_layout(const amdt_cairo_page *page);
uint32_t amdt_cairo_page_width(const amdt_cairo_page *page); /* outer extent including horizontal overflow */
uint32_t amdt_cairo_page_height(const amdt_cairo_page *page); /* natural outer height in pixels */

/* True when built with the optional pinned Unicode boundary adapter.
 * Enables restricted mixed LTR itemization and conservative CJK wrapping. */
int amdt_cairo_unicode_breaks_available(void);

/* Optional, best-effort per-page vertical ink index for repeated viewports.
 * Uses actual recorded draw extents, not merely layout advance boxes.
 * Returns 1 when available, 0 for small/unsupported/unsuitable pages or
 * allocation/backend failures. No correctness dependency on the index.
 * Serialized use. The page owns and releases the bounded index. */
int amdt_cairo_page_prepare_viewport(amdt_cairo_page *page);

/* Render a white, opaque ARGB32 image viewport. Width/height: 1..4096 pixels.
 * Scroll offsets are integer document pixels (nonnegative).
 * All-or-nothing: *out is NULL on failure. Serialized use only for now. */
amdt_status amdt_cairo_render(const amdt_cairo_page *page, uint32_t width, uint32_t height,
                             uint32_t scroll_x, uint32_t scroll_y,
                             amdt_cairo_bitmap **out);
/* Extended renderer: optional range and syntax coloring switch. Selection
 * is logical, validated against the page's document. NULL options = syntax on
 * and no selection. The original render entry point uses that default. */
typedef struct {
    const amdt_selection *selection;
    int syntax_highlight;
} amdt_cairo_render_options;
amdt_status amdt_cairo_render_ex(const amdt_cairo_page *page,uint32_t width,uint32_t height,
                                 uint32_t scroll_x,uint32_t scroll_y,
                                 const amdt_cairo_render_options *options,
                                 amdt_cairo_bitmap **out);
/* Per-call diagnostics. The full reference path bypasses culling even when
 * an index exists. All stats describe actual traversal, not timing.
 * On failure the partially accumulated counts are diagnostic only. */
typedef struct {
    uint32_t lines_total,lines_examined,lines_drawn;
    uint32_t fragments_total,fragments_drawn;
    uint32_t cells_total,cells_drawn;
    int indexed;
} amdt_cairo_render_stats;
amdt_status amdt_cairo_render_profiled(const amdt_cairo_page *page,uint32_t width,uint32_t height,
                                      uint32_t scroll_x,uint32_t scroll_y,
                                      const amdt_cairo_render_options *options,int reference,
                                      amdt_cairo_render_stats *stats,amdt_cairo_bitmap **out);
/* Nearest selectable cluster boundary in viewport pixels, including scroll.
 * Snaps across blanks to the nearest nonempty line/fragment. LTR profile only.
 * No caret exists in an entirely empty document. */
amdt_status amdt_cairo_caret_at(const amdt_cairo_page *page,int32_t x,int32_t y,
                               uint32_t scroll_x,uint32_t scroll_y,amdt_caret *out);
/* Exact clickable control/link hit in a rendered viewport. Outside
 * the viewport, blank regions or scroll padding return NONE. No side effect.
 * Pass the same viewport dimensions/scroll used to render the image. */
amdt_status amdt_cairo_action_at(const amdt_cairo_page *page,uint32_t viewport_width,
                                uint32_t viewport_height,int32_t x,int32_t y,
                                uint32_t scroll_x,uint32_t scroll_y,amdt_action *out);
/* Convert a resolved same-document anchor to a scroll offset in pixels.
 * Caller clamps to its viewport/scroll range. */
int amdt_cairo_anchor_scroll(const amdt_cairo_page *page,const amdt_navigation *navigation,
                             uint32_t *scroll_y);
void amdt_cairo_bitmap_free(amdt_cairo_bitmap *bitmap);
uint32_t amdt_cairo_bitmap_width(const amdt_cairo_bitmap *bitmap);
uint32_t amdt_cairo_bitmap_height(const amdt_cairo_bitmap *bitmap);
/* Borrowed native-endian premultiplied ARGB32 rows; stride in bytes. */
const unsigned char *amdt_cairo_bitmap_data(const amdt_cairo_bitmap *bitmap, size_t *stride);
/* Canonical AARRGGBB word, independently of target byte order. */
amdt_status amdt_cairo_bitmap_pixel(const amdt_cairo_bitmap *bitmap, uint32_t x, uint32_t y,
                                   uint32_t *argb);
/* Optional host PNG output. Fails if Cairo lacks PNG support. */
amdt_status amdt_cairo_bitmap_png(const amdt_cairo_bitmap *bitmap, const char *path);

#ifdef __cplusplus
}
#endif
#endif
