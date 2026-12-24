#ifndef AMDT_VIEWER_BIDI_H
#define AMDT_VIEWER_BIDI_H
#include "amdt_viewer.h"
#include "amdt_cairo_bidi_page.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Optional bidi backend for the same serialized per-document controller.
 * The document/fonts (and optional cancellation context) must outlive the
 * viewer. Link/copy events are intents only, never OS operations. All
 * existing viewer APIs except the legacy page accessor work on this mode. */
amdt_status amdt_viewer_create_bidi(const amdt_document *,const amdt_cairo_fonts *,
                                    uint32_t width,uint32_t height,const amdt_bidi_page_options *,
                                    amdt_viewer **);
const amdt_cairo_bidi_page *amdt_viewer_bidi_page(const amdt_viewer *);
/* Other pictures than those of the options, for the pages made from now on:
 * amdt_viewer_refresh() makes one. What was there before must live until then. */
void amdt_viewer_bidi_pictures(amdt_viewer *,const amdt_pictures *);
/* The caret and the keyboard are the controller's: amdt_controller.h. */
#define amdt_viewer_bidi_caret_get amdt_viewer_caret_get
#define amdt_viewer_bidi_caret_set amdt_viewer_caret_set
#define amdt_viewer_bidi_step amdt_viewer_step
#define amdt_viewer_bidi_vertical amdt_viewer_vertical
#define amdt_viewer_bidi_select_all amdt_viewer_select_all
#define amdt_viewer_bidi_focus amdt_viewer_focus
#define amdt_viewer_bidi_focus_step amdt_viewer_focus_step
#define amdt_viewer_bidi_select_word amdt_viewer_select_word
#ifdef __cplusplus
}
#endif
#endif
