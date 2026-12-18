#ifndef AMDT_CAIRO_BIDI_INTERNAL_H
#define AMDT_CAIRO_BIDI_INTERNAL_H
/* Private cooperation between Cairo scope and experimental page compositor. */
#include "amdt_cairo_bidi.h"
#include <cairo.h>
amdt_status amdt_bidi_scope_build_content(const amdt_bidi_shape_analysis *,
                                        const amdt_cairo_fonts *,uint32_t,
                                        const amdt_bidi_wrap_options *,amdt_cairo_bidi_scope **);
amdt_bidi_wrap_stats amdt_bidi_scope_work(const amdt_cairo_bidi_scope *);
amdt_status amdt_bidi_scope_paint(const amdt_cairo_bidi_scope *,cairo_t *,double,double,
                                 const amdt_cairo_bidi_scope_render_options *);
amdt_status amdt_bidi_canvas_create(uint32_t,uint32_t,amdt_cairo_bitmap **,cairo_t **);
amdt_status amdt_bidi_canvas_finish(cairo_t *);
amdt_status amdt_bidi_label(const amdt_cairo_font *,const char *,cairo_t *,double,double,
                            uint32_t *,uint32_t *);
#endif
