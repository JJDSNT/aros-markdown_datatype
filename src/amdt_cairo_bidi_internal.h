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
typedef struct amdt_bidi_literal amdt_bidi_literal;
typedef struct { uint32_t bytes,lines,fragments,glyphs,rtl_fragments,escaped_fragments; } amdt_bidi_literal_stats;
amdt_status amdt_bidi_literal_build(const amdt_document *,uint32_t block,
                                    const amdt_cairo_fonts *,uint32_t width,
                                    uint32_t max_bytes,uint32_t max_lines,uint32_t max_fragments,uint32_t max_glyphs,
                                    int (*cancel)(void *),void *,amdt_bidi_literal **);
void amdt_bidi_literal_free(amdt_bidi_literal *);
const amdt_layout *amdt_bidi_literal_layout(const amdt_bidi_literal *);
amdt_bidi_literal_stats amdt_bidi_literal_work(const amdt_bidi_literal *);
uint32_t amdt_bidi_literal_stop_count(const amdt_bidi_literal *);
amdt_status amdt_bidi_literal_stop_at(const amdt_bidi_literal *,uint32_t,
                                      amdt_bidi_visual_stop *,uint32_t *y,uint32_t *height);
amdt_status amdt_bidi_literal_semantic(const amdt_bidi_literal *,amdt_bidi_visual_position,amdt_caret *);
uint32_t amdt_bidi_literal_find(const amdt_bidi_literal *,amdt_caret,amdt_display_affinity);
amdt_status amdt_bidi_literal_hit(const amdt_bidi_literal *,int64_t,int64_t,amdt_bidi_visual_position *);
amdt_status amdt_bidi_literal_paint(const amdt_bidi_literal *,cairo_t *,double,double,
                                    const amdt_cairo_render_options *,const amdt_bidi_visual_position *);
#endif
