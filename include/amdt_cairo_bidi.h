#ifndef AMDT_CAIRO_BIDI_H
#define AMDT_CAIRO_BIDI_H
#include "amdt_cairo.h"
#include "amdt_bidi_wrap.h"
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
amdt_status amdt_cairo_render_bidi_scope(const amdt_bidi_shape_analysis *analysis,
                                        const amdt_cairo_fonts *fonts,uint32_t width,uint32_t height,
                                        const amdt_bidi_wrap_options *fit_options,
                                        amdt_cairo_bidi_scope_stats *stats,amdt_cairo_bitmap **out);
#ifdef __cplusplus
}
#endif
#endif
