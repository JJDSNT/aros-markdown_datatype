#ifndef AMDT_BIDI_GEOMETRY_H
#define AMDT_BIDI_GEOMETRY_H
#include "amdt_bidi_wrap.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Experimental same-scope advance geometry. Content-relative 26.6 px.
 * Not a glyph-ink hit test, document/viewer or public AROS ABI. */
#define AMDT_BIDI_GEOMETRY_CLUSTER_LIMIT AMDT_DISPLAY_BYTE_LIMIT
#define AMDT_BIDI_GEOMETRY_STOP_LIMIT (2u*AMDT_DISPLAY_BYTE_LIMIT+2u*AMDT_BIDI_WRAP_LINE_LIMIT)
enum { AMDT_VISUAL_BEFORE=1u, AMDT_VISUAL_AFTER=2u };
typedef struct {
    uint32_t line,x,offset;
    uint8_t affinities; /* mask; one or both semantic affinity choices */
} amdt_bidi_visual_stop;
typedef struct {
    uint32_t stop; /* visual stop index in THIS geometry, not stable on reflow */
    amdt_display_affinity affinity;
} amdt_bidi_visual_position;
typedef struct {
    uint32_t line,x,width,offset,length,link,image;
    uint32_t left_stop,right_stop;
    uint8_t level;
} amdt_bidi_visual_cluster;
typedef struct {
    uint32_t x,y,width,height,offset,length,visible_length;
    uint32_t first_cluster,cluster_count,first_stop,stop_count;
} amdt_bidi_visual_line;
typedef struct { uint32_t x,y,width,height,line; } amdt_bidi_selection_rect;
typedef struct { uint32_t start,end; } amdt_bidi_display_range;
typedef struct amdt_bidi_geometry amdt_bidi_geometry;

/* Requires the same live display used to build the wrapped plan. Geometry
 * copies ranges/boxes; display must outlive it. Wrapped/glyph plans need
 * not outlive the geometry. Empty scope = no geometry stops. */
amdt_status amdt_bidi_geometry_build(const amdt_bidi_wrapped *wrapped,const amdt_display *display,
                                    amdt_bidi_geometry **out);
void amdt_bidi_geometry_free(amdt_bidi_geometry *geometry);
uint32_t amdt_bidi_geometry_line_count(const amdt_bidi_geometry *geometry);
uint32_t amdt_bidi_geometry_cluster_count(const amdt_bidi_geometry *geometry);
uint32_t amdt_bidi_geometry_stop_count(const amdt_bidi_geometry *geometry);
const amdt_bidi_visual_line *amdt_bidi_geometry_line(const amdt_bidi_geometry *geometry,uint32_t index);
const amdt_bidi_visual_cluster *amdt_bidi_geometry_cluster(const amdt_bidi_geometry *geometry,uint32_t index);
const amdt_bidi_visual_stop *amdt_bidi_geometry_stop(const amdt_bidi_geometry *geometry,uint32_t index);

/* Clamp pointer to nearest physical line then visual cluster edge; ties at
 * midpoint choose right. Gaps choose nearest line (tie next). No hit on
 * empty scope. Hidden consumed separators have traversal stops but no
 * independent clickable area; blank line hit means logical start. */
amdt_status amdt_bidi_geometry_caret_at(const amdt_bidi_geometry *geometry,int64_t x,int64_t y,
                                        amdt_bidi_visual_position *out);
/* Exact positive-advance cluster hit inside half-open line/cluster box.
 * Return AMDT_NONE for blank, padding, zero width, trimmed gap, separator.
 * A link ID is routing metadata, never authorization or navigation. */
uint32_t amdt_bidi_geometry_link_at(const amdt_bidi_geometry *geometry,int64_t x,int64_t y);
/* Traverse visual stops left-to-right then next line (step=+1); reverse
 * with -1. Same logical offset at distinct visual positions retained.
 * No wrapping at scope ends. Returns INVALID_ARGUMENT if no next stop. */
amdt_status amdt_bidi_geometry_step(const amdt_bidi_geometry *geometry,amdt_bidi_visual_position from,
                                    int step,amdt_bidi_visual_position *out);
/* Find exact offset/affinity at or after first_stop (enumerate ambiguities).
 * Returns AMDT_NONE if absent (e.g. interior of unsplittable ligature). */
uint32_t amdt_bidi_geometry_find(const amdt_bidi_geometry *geometry,uint32_t offset,
                                 amdt_display_affinity affinity,uint32_t first_stop);
amdt_status amdt_bidi_geometry_semantic(const amdt_bidi_geometry *geometry,amdt_bidi_visual_position position,
                                        amdt_caret *out);
amdt_status amdt_bidi_geometry_range(const amdt_bidi_geometry *geometry,amdt_bidi_visual_position a,
                                     amdt_bidi_visual_position b,amdt_bidi_display_range *out);
amdt_status amdt_bidi_geometry_selection(const amdt_bidi_geometry *geometry,amdt_bidi_visual_position a,
                                         amdt_bidi_visual_position b,amdt_selection *out);
/* Half-open logical byte range, scalar endpoints. Paint the complete
 * intersecting visual clusters (including indivisible ligatures); merge
 * adjacent selected advance boxes only. Hidden bytes copy logically but
 * have no independent rectangle. NULL rects queries count. Insufficient
 * capacity => LIMIT, report required count, no partial writes. */
amdt_status amdt_bidi_geometry_rects(const amdt_bidi_geometry *geometry,amdt_bidi_display_range range,
                                     amdt_bidi_selection_rect *rects,uint32_t capacity,uint32_t *count);
#ifdef __cplusplus
}
#endif
#endif
