#ifndef AMDT_CAIRO_BIDI_PAGE_H
#define AMDT_CAIRO_BIDI_PAGE_H
#include "amdt_cairo_bidi.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Experimental retained document compositor. Separate from the existing
 * page/viewer ABI. Prose, headings, list groups, quotes, rules, GFM cells.
 * Code/HTML blocks fail atomically rather than being omitted or misdrawn.
 * The immutable document and font objects must outlive the page; the
 * portfolio is copied. Serialized use, no native ABI or side effects. */
#define AMDT_BIDI_PAGE_SCOPE_LIMIT 2048u
#define AMDT_BIDI_PAGE_LINE_LIMIT 16384u
#define AMDT_BIDI_PAGE_GLYPH_LIMIT 524288u
#define AMDT_BIDI_PAGE_PROBE_LIMIT 65536u
#define AMDT_BIDI_PAGE_BYTE_BUDGET (64u*1024u*1024u)
#define AMDT_BIDI_PAGE_EXTENT_LIMIT (1u<<20)
typedef struct amdt_cairo_bidi_page amdt_cairo_bidi_page;
typedef struct {
    uint32_t max_scopes,max_lines,max_glyphs,max_probes,max_probe_bytes;
    int (*cancel)(void *context);
    void *cancel_context;
} amdt_bidi_page_options;
/* Origins and extents in whole document pixels. Scope geometry uses
 * local 26.6 pixels relative to x/y. Cell rectangle includes padding. */
typedef struct {
    uint32_t block,group,x,y,width,height;
    uint32_t cell_x,cell_y,cell_width,cell_height; /* width=0 outside table */
    const amdt_display *display;
    const amdt_bidi_geometry *geometry;
} amdt_bidi_page_box;
typedef struct {
    uint32_t scope;
    amdt_bidi_visual_position position;
} amdt_bidi_page_position;
typedef struct {
    uint32_t scopes,lines,glyphs,probes,probe_bytes;
} amdt_bidi_page_stats; /* cumulative fit work, including provisional table pass */
void amdt_bidi_page_options_init(amdt_bidi_page_options *);
amdt_status amdt_cairo_bidi_page_build(const amdt_document *,const amdt_cairo_fonts *,
                                       uint32_t width,const amdt_bidi_page_options *,
                                       amdt_cairo_bidi_page **);
void amdt_cairo_bidi_page_free(amdt_cairo_bidi_page *);
uint32_t amdt_cairo_bidi_page_width(const amdt_cairo_bidi_page *);
uint32_t amdt_cairo_bidi_page_height(const amdt_cairo_bidi_page *);
uint32_t amdt_cairo_bidi_page_count(const amdt_cairo_bidi_page *);
const amdt_bidi_page_box *amdt_cairo_bidi_page_box(const amdt_cairo_bidi_page *,uint32_t);
amdt_bidi_page_stats amdt_cairo_bidi_page_statistics(const amdt_cairo_bidi_page *);
/* Viewport scroll is in whole document pixels. No native side effects.
 * Selection is logical, can cross scopes and table cells. Viewport axes
 * are 1..4096 px; scroll offsets <= AMDT_BIDI_PAGE_EXTENT_LIMIT. */
amdt_status amdt_cairo_bidi_page_render(const amdt_cairo_bidi_page *,uint32_t width,uint32_t height,
                                        uint32_t scroll_x,uint32_t scroll_y,
                                        const amdt_selection *,const amdt_bidi_page_position *,
                                        amdt_cairo_bitmap **);
amdt_status amdt_cairo_bidi_page_caret_at(const amdt_cairo_bidi_page *,int32_t x,int32_t y,
                                          uint32_t scroll_x,uint32_t scroll_y,amdt_bidi_page_position *);
amdt_action amdt_cairo_bidi_page_action_at(const amdt_cairo_bidi_page *,uint32_t width,uint32_t height,
                                          int32_t x,int32_t y,uint32_t scroll_x,uint32_t scroll_y);
amdt_status amdt_cairo_bidi_page_selection(const amdt_cairo_bidi_page *,amdt_bidi_page_position,
                                           amdt_bidi_page_position,amdt_selection *);
/* Reflow-stable scope identity + logical display offset/affinity (first
 * matching stop; enumerate alternatives via the scope geometry). */
amdt_status amdt_cairo_bidi_page_find(const amdt_cairo_bidi_page *,uint32_t block,uint32_t group,
                                      uint32_t offset,amdt_display_affinity,amdt_bidi_page_position *);
int amdt_cairo_bidi_page_anchor_scroll(const amdt_cairo_bidi_page *,const amdt_navigation *,uint32_t *);
#ifdef __cplusplus
}
#endif
#endif
