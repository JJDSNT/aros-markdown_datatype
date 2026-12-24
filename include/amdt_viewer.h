#ifndef AMDT_VIEWER_H
#define AMDT_VIEWER_H
#include "amdt_cairo.h"
#include "amdt_controller.h"
#ifdef __cplusplus
extern "C" {
#endif
/* The controller with a page drawn by Cairo. Fonts are borrowed until free. */
amdt_status amdt_viewer_create(const amdt_document *doc,const amdt_cairo_fonts *fonts,
                               uint32_t width,uint32_t height,amdt_viewer **out);
/* Borrowed for inspection only; invalidated by successful width change/free. */
const amdt_cairo_page *amdt_viewer_page(const amdt_viewer *viewer);
amdt_status amdt_viewer_render(const amdt_viewer *viewer,int syntax_highlight,
                              amdt_cairo_bitmap **out);
#ifdef __cplusplus
}
#endif
#endif
