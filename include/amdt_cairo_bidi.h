#ifndef AMDT_CAIRO_BIDI_H
#define AMDT_CAIRO_BIDI_H
#include "amdt_cairo.h"
#include "amdt_bidi_geometry.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Experimental line-only raster path, built with AMDT_WITH_BIDI_SHAPING.
 * Caller has already chosen the line range. No whole-page layout, scroll,
 * right alignment, selection/hit testing or native DataTypes changes.
 * White image, left inset 12 px, common baseline, same font selection and
 * decoration rules as existing Cairo path. Clips to 1..4096 px viewport.
 * Analysis and font portfolio remain borrowed for the duration of call. */
amdt_status amdt_cairo_render_bidi_line(const amdt_bidi_shape_analysis *analysis,uint32_t paragraph,
                                       uint32_t offset,uint32_t length,const amdt_cairo_fonts *fonts,
                                       uint32_t width,uint32_t height,amdt_cairo_bitmap **out);
/* Experimental one-scope wrapping raster, not document layout. Width
 * determines available content width (inset min(12,width/4)); an optional
 * fit-options width is overridden. Height clips the image. Base RTL
 * lines right-align when fitting, LTR/overflow lines left-align.
 * Stats are optional, filled on success only (natural content height
 * excludes inset, all geometry 26.6 px). */
typedef struct { uint32_t lines,overflow,content_width,content_height; } amdt_cairo_bidi_scope_stats;
/* Retained interactive scope: build once per width, draw/hit repeatedly.
 * Borrows the original live display and fonts, not the analysis object.
 * Coordinates for pointer calls are viewport pixels without scrolling.
 * Caret positions/stop IDs belong to this scope only, rebuild on reflow
 * and restore from logical offset + affinity via geometry_find. */
typedef struct amdt_cairo_bidi_scope amdt_cairo_bidi_scope;
typedef struct {
    const amdt_bidi_display_range *selection;
    const amdt_bidi_visual_position *caret;
} amdt_cairo_bidi_scope_render_options;
amdt_status amdt_cairo_bidi_scope_build(const amdt_bidi_shape_analysis *analysis,
                                       const amdt_cairo_fonts *fonts,uint32_t width,
                                       const amdt_bidi_wrap_options *fit_options,
                                       amdt_cairo_bidi_scope **out);
void amdt_cairo_bidi_scope_free(amdt_cairo_bidi_scope *scope);
const amdt_bidi_geometry *amdt_cairo_bidi_scope_geometry(const amdt_cairo_bidi_scope *scope);
amdt_cairo_bidi_scope_stats amdt_cairo_bidi_scope_statistics(const amdt_cairo_bidi_scope *scope);
amdt_status amdt_cairo_bidi_scope_render(const amdt_cairo_bidi_scope *scope,uint32_t height,
                                         const amdt_cairo_bidi_scope_render_options *options,
                                         amdt_cairo_bitmap **out);
amdt_status amdt_cairo_bidi_scope_caret_at(const amdt_cairo_bidi_scope *scope,int32_t x,int32_t y,
                                           amdt_bidi_visual_position *out);
uint32_t amdt_cairo_bidi_scope_link_at(const amdt_cairo_bidi_scope *scope,uint32_t height,
                                      int32_t x,int32_t y);
amdt_status amdt_cairo_render_bidi_scope(const amdt_bidi_shape_analysis *analysis,
                                        const amdt_cairo_fonts *fonts,uint32_t width,uint32_t height,
                                        const amdt_bidi_wrap_options *fit_options,
                                        amdt_cairo_bidi_scope_stats *stats,amdt_cairo_bitmap **out);
#ifdef __cplusplus
}
#endif
#endif
