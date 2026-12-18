#ifndef AMDT_DISPLAY_UNICODE_H
#define AMDT_DISPLAY_UNICODE_H
#include "amdt_display.h"
#include "amdt_unicode.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Optional paragraph-scope Unicode analysis with the pinned boundary
 * adapter. No visual ordering, glyph metrics, shaping or wrapping here.
 * The display projection must outlive the analysis. Style/link transitions
 * do not insert characters or artificial grapheme/line boundaries. */
typedef struct amdt_display_unicode amdt_display_unicode;
amdt_status amdt_display_unicode_build(const amdt_display *display,amdt_display_unicode **out);
void amdt_display_unicode_free(amdt_display_unicode *analysis);
/* Borrowed flags (one per display byte, AMDT_U_*), NULL if empty. */
const unsigned char *amdt_display_unicode_flags(const amdt_display_unicode *analysis,size_t *length);
/* Snap a scalar boundary to previous/next whole-display grapheme boundary
 * according to affinity. The requested affinity also resolves a semantic
 * run junction. Both outputs required; unchanged on failure. */
amdt_status amdt_display_unicode_snap(const amdt_display_unicode *analysis,uint32_t offset,
                                     amdt_display_affinity affinity,uint32_t *snapped,amdt_caret *caret);
/* Expand a nonempty interval outward to complete graphemes and map to a
 * semantic selection. Empty intervals snap AFTER and remain empty.
 * Endpoints must already be UTF-8 scalar boundaries. */
amdt_status amdt_display_unicode_selection(const amdt_display_unicode *analysis,uint32_t start,
                                         uint32_t end,amdt_selection *out);
#ifdef __cplusplus
}
#endif
#endif
