#ifndef AMDT_CAIRO_BIDI_PAGE_H
#define AMDT_CAIRO_BIDI_PAGE_H
#include "amdt_cairo_bidi.h"
#ifdef __cplusplus
extern "C" {
#endif
/* The document compositor (docs/architecture.md). Prose, headings, list groups, quotes, rules, GFM cells.
 * Code/HTML blocks use source-ordered literal layout with isolated RTL
 * letter runs and visible control/missing-grapheme labels; unsupported
 * geometry fails atomically rather than omitting content.
 * The immutable document and font objects must outlive the page; the
 * portfolio is copied. Serialized use, no native ABI or side effects. */
/* Longest page side: whole pixels whose 26.6 value fits a signed 32-bit
 * coordinate. The only fixed bound on a page. */
#define AMDT_BIDI_PAGE_EXTENT_LIMIT (0x3fffffffu/64u)
/* Glyphs kept ready between calls by default, about 150 bytes each. */
#define AMDT_BIDI_PAGE_CACHE_GLYPHS 8192u
typedef struct amdt_cairo_bidi_page amdt_cairo_bidi_page;
typedef struct {
    uint32_t max_scopes,max_lines,max_glyphs,max_probes,max_probe_bytes;
    uint32_t max_literal_bytes,max_literal_fragments;
    /* A page keeps the measures of every block, and glyphs only for recently
     * used ones: this many, or twice those of the last view if that is more.
     * AMDT_UNLIMITED keeps everything. The rest is remade when needed, which
     * can fail with AMDT_OUT_OF_MEMORY in any later call. */
    uint32_t cache_glyphs;
    /* A page of the same document and fonts at another width, or NULL. Blocks
     * that did not wrap there and still fit keep their measures without being
     * shaped again. Only used during the build. */
    const struct amdt_cairo_bidi_page *previous;
    int (*cancel)(void *context);
    void *cancel_context;
    /* NULL: alternative texts. Must outlive the page. Another pointer than that
     * of `previous` tells that every block is to be measured again. */
    const amdt_pictures *pictures;
} amdt_bidi_page_options;
/* Origins and extents in whole document pixels. Scope geometry uses
 * local 26.6 pixels relative to x/y. Cell rectangle includes padding.
 * display/geometry/literal belong to the glyph cache: use them before the
 * next call on the same page. */
typedef struct {
    uint32_t block,group,x,y,width,height;
    uint32_t cell_x,cell_y,cell_width,cell_height; /* width=0 outside table */
    const amdt_display *display;
    const amdt_bidi_geometry *geometry;
    const amdt_layout *literal; /* non-NULL for code/HTML; display/geometry NULL */
} amdt_bidi_page_box;
typedef amdt_page_position amdt_bidi_page_position; /* stops of literal blocks included */
typedef struct {
    uint32_t scopes,lines,glyphs,probes,probe_bytes;
    uint32_t literal_blocks,literal_bytes,literal_fragments;
    uint32_t literal_rtl_fragments,literal_escaped_fragments;
    uint32_t missing; /* graphemes shown by a substitute mark, also in code */
    uint32_t reused; /* blocks measured from the previous page */
    uint32_t cached_glyphs,remade; /* now kept; blocks remade since the build */
} amdt_bidi_page_stats; /* cumulative fit work, including provisional table pass */
void amdt_bidi_page_options_init(amdt_bidi_page_options *);
amdt_status amdt_cairo_bidi_page_build(const amdt_document *,const amdt_cairo_fonts *,
                                       uint32_t width,const amdt_bidi_page_options *,
                                       amdt_cairo_bidi_page **);
void amdt_cairo_bidi_page_free(amdt_cairo_bidi_page *);
uint32_t amdt_cairo_bidi_page_width(const amdt_cairo_bidi_page *);
uint32_t amdt_cairo_bidi_page_height(const amdt_cairo_bidi_page *);
uint32_t amdt_cairo_bidi_page_count(const amdt_cairo_bidi_page *);
/* NULL for a bad index or when the block could not be remade. */
const amdt_bidi_page_box *amdt_cairo_bidi_page_box(const amdt_cairo_bidi_page *,uint32_t);
amdt_bidi_page_stats amdt_cairo_bidi_page_statistics(const amdt_cairo_bidi_page *);
/* Viewport scroll is in whole document pixels. No native side effects.
 * Selection is logical, can cross scopes and table cells. Viewport axes
 * are 1..4096 px; scroll offsets <= AMDT_BIDI_PAGE_EXTENT_LIMIT. */
amdt_status amdt_cairo_bidi_page_render(const amdt_cairo_bidi_page *,uint32_t width,uint32_t height,
                                        uint32_t scroll_x,uint32_t scroll_y,
                                        const amdt_selection *,const amdt_bidi_page_position *,
                                        amdt_cairo_bitmap **);
/* NULL options use syntax highlighting with no selection/caret.
 * Original render entry point retains syntax-on defaults. */
typedef struct {
    const amdt_selection *selection;
    const amdt_bidi_page_position *caret;
    int syntax_highlight;
    uint32_t focus; /* a link or code block to outline, 0 = none */
} amdt_bidi_page_render_options;
amdt_status amdt_cairo_bidi_page_render_ex(const amdt_cairo_bidi_page *,uint32_t width,uint32_t height,
                                           uint32_t scroll_x,uint32_t scroll_y,
                                           const amdt_bidi_page_render_options *,amdt_cairo_bitmap **);
/* Pointer snap prioritizes vertical flow, then horizontal distance
 * (cell bounds for table rows). Exact link hit testing stays separate. */
amdt_status amdt_cairo_bidi_page_caret_at(const amdt_cairo_bidi_page *,int32_t x,int32_t y,
                                          uint32_t scroll_x,uint32_t scroll_y,amdt_bidi_page_position *);
amdt_action amdt_cairo_bidi_page_action_at(const amdt_cairo_bidi_page *,uint32_t width,uint32_t height,
                                          int32_t x,int32_t y,uint32_t scroll_x,uint32_t scroll_y);
amdt_status amdt_cairo_bidi_page_selection(const amdt_cairo_bidi_page *,amdt_bidi_page_position,
                                           amdt_bidi_page_position,amdt_selection *);
/* Retrieve the original leaf position, and restore it after reflow.
 * Exact represented scalar/cluster edges only, with requested affinity.
 * Literal block endpoints use this API rather than display offsets. */
amdt_status amdt_cairo_bidi_page_semantic(const amdt_cairo_bidi_page *,amdt_bidi_page_position,amdt_caret *);
amdt_status amdt_cairo_bidi_page_find_semantic(const amdt_cairo_bidi_page *,amdt_caret,amdt_display_affinity,
                                               amdt_bidi_page_position *);
/* Reflow-stable prose scope identity + logical display offset/affinity (first
 * matching stop; enumerate alternatives via the scope geometry). */
amdt_status amdt_cairo_bidi_page_find(const amdt_cairo_bidi_page *,uint32_t block,uint32_t group,
                                      uint32_t offset,amdt_display_affinity,amdt_bidi_page_position *);
/* Visual traversal in scope order, left-to-right across each physical
 * line and then next line, retaining ambiguous stops. Literal blocks
 * participate. Empty scopes are skipped. No wrap at either document edge. */
amdt_status amdt_cairo_bidi_page_edge(const amdt_cairo_bidi_page *,int end,amdt_bidi_page_position *);
amdt_status amdt_cairo_bidi_page_step(const amdt_cairo_bidi_page *,amdt_bidi_page_position from,
                                     int step,amdt_bidi_page_position *);
/* Exact document-space caret point (26.6 pixels), before rounding.
 * Vertical movement chooses the closest physical line top strictly in
 * direction (-1 up, +1 down), then the caret nearest preferred_x_26_6.
 * For each table row consider only the selectable cell nearest that X;
 * short cells do not send the caret sideways into taller neighbors.
 * Ties in X choose the right coordinate, then the first stored stop.
 * No wrapping; INVALID_ARGUMENT at an edge or for an invalid position. */
amdt_status amdt_cairo_bidi_page_caret_point(const amdt_cairo_bidi_page *,amdt_bidi_page_position,
                                            uint32_t *x_26_6,uint32_t *y_26_6);
amdt_status amdt_cairo_bidi_page_vertical(const amdt_cairo_bidi_page *,amdt_bidi_page_position from,
                                         int direction,uint32_t preferred_x_26_6,amdt_bidi_page_position *);
typedef amdt_page_rect amdt_bidi_page_caret_rect;
/* Document pixel box enclosing the painted caret, independent of scroll. */
amdt_status amdt_cairo_bidi_page_caret_rect(const amdt_cairo_bidi_page *,amdt_bidi_page_position,
                                           amdt_bidi_page_caret_rect *);
/* Where a link is, one box for each piece in visual order, or the copy button
 * of a code block; document pixels. Writes up to `capacity` boxes and returns
 * how many there are: 0 if the node is no target or nothing of it is shown. */
amdt_status amdt_cairo_bidi_page_target(const amdt_cairo_bidi_page *,uint32_t node,
                                        amdt_bidi_page_caret_rect *,uint32_t capacity,uint32_t *count);
/* The next target in document order (direction 1 or -1) after node `from`, going
 * on at the other end. With from = 0 the first that reaches into top..bottom or
 * beyond it in that direction. INVALID_ARGUMENT if the page has no target. */
amdt_status amdt_cairo_bidi_page_next_target(const amdt_cairo_bidi_page *,uint32_t from,int direction,
                                             uint32_t top,uint32_t bottom,uint32_t *node);
/* Select all logical displayed content, not visual first/last stops;
 * decorations, code controls and Markdown markup are not selected. */
amdt_status amdt_cairo_bidi_page_select_all(const amdt_cairo_bidi_page *,amdt_selection *);
int amdt_cairo_bidi_page_anchor_scroll(const amdt_cairo_bidi_page *,const amdt_navigation *,uint32_t *);
#ifdef __cplusplus
}
#endif
#endif
