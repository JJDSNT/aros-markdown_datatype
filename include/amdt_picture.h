#ifndef AMDT_PICTURE_H
#define AMDT_PICTURE_H
#include "amdt_action.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Pictures of a document. The core neither opens nor decodes files: the host
 * does, and tells here what it has. */

/* What a page asks of its host; both calls are repeated freely and give the
 * same answers while a page made with them lives. */
typedef struct {
    void *context;
    /* The size in pixels of the picture of an IMAGE node; 0: there is none to
     * show, and its alternative text goes there. */
    int (*size)(void *context,uint32_t image,uint32_t *width,uint32_t *height);
    /* Row y of the picture drawn width*height large: premultiplied ARGB, each
     * pixel a uint32_t. */
    void (*row)(void *context,uint32_t image,uint32_t width,uint32_t height,uint32_t y,uint32_t *out);
} amdt_pictures;

/* A picture wider than the room is made smaller, but not narrower than this. */
#define AMDT_PICTURE_LEAST 32u
/* Neither side is drawn longer. */
#define AMDT_PICTURE_SIDE 16384u
/* The size at which an image goes into a line with this room; 0: its text goes
 * there. `pictures` can be NULL. */
int amdt_picture_fit(const amdt_pictures *pictures,uint32_t image,uint32_t room,uint32_t *width,uint32_t *height);

/* The text positions that a picture takes the place of: all of its alternative
 * text, or, without any, the two sides of the node itself. */
void amdt_picture_range(const amdt_document *document,uint32_t image,amdt_caret *start,amdt_caret *end);

/* Where the picture of an IMAGE node is, for amdt_action_path(): RELATIVE or
 * nothing to be opened. The network never is. */
amdt_status amdt_picture_navigation(const amdt_document *document,uint32_t image,amdt_navigation *out);

/* A decoded picture, or a smaller copy of it, premultiplied ARGB. */
typedef struct { uint32_t width,height; const uint32_t *pixels; } amdt_pixels;
/* One row of it drawn width*height large: the mean of the pixels that fall on
 * each one, or the nearest one when it is made larger. */
void amdt_picture_row(const amdt_pixels *from,uint32_t width,uint32_t height,uint32_t y,uint32_t *out);

/* The size that the first bytes of a PNG, GIF, BMP, ILBM or JPEG file tell, to
 * refuse a huge one before its decoder takes the memory. 0: not told. */
#define AMDT_PICTURE_HEAD 4096u
int amdt_picture_peek(const unsigned char *bytes,size_t length,uint32_t *width,uint32_t *height);
#ifdef __cplusplus
}
#endif
#endif
