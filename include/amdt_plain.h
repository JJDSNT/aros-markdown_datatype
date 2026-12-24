#ifndef AMDT_PLAIN_H
#define AMDT_PLAIN_H
#include "amdt_page.h"
#include "amdt_picture.h"
#ifdef __cplusplus
extern "C" {
#endif
/* A page for hosts that draw rectangles and texts of single-byte fonts, such
 * as graphics.library: no antialiasing, no shaping, left to right. All units
 * are pixels. Text is ISO-8859-1 as in amdt_textrows.h. The host has the fonts
 * and draws; this decides what goes where. */
enum { AMDT_FACE_BODY, AMDT_FACE_BOLD, AMDT_FACE_ITALIC, AMDT_FACE_BOLD_ITALIC, AMDT_FACE_MONO,
       AMDT_FACE_MONO_BOLD, AMDT_FACE_HEADING1, AMDT_FACE_HEADING2, AMDT_FACE_HEADING3, AMDT_FACES };
enum { AMDT_COLOUR_BACK, AMDT_COLOUR_TEXT, AMDT_COLOUR_HEADING, AMDT_COLOUR_LINK, AMDT_COLOUR_LINE,
       AMDT_COLOUR_CODE_BACK, AMDT_COLOUR_HEAD_BACK, AMDT_COLOUR_MARK, AMDT_COLOUR_MARK_TEXT, AMDT_COLOURS };

/* The advance of a text is the sum of those of its bytes. */
typedef struct {
    uint16_t advance[256];
    uint16_t ascent, descent; /* rows above the baseline, and from it on */
} amdt_plain_face;
typedef struct {
    const amdt_plain_face *face[AMDT_FACES]; /* several can be the same */
    int (*cancel)(void *context);
    void *cancel_context;
    /* NULL: alternative texts. Another pointer than for the last page tells that
     * every block is to be laid out again. */
    const amdt_pictures *pictures;
} amdt_plain_options;

/* x and y can be outside of what is visible: the host clips. */
typedef struct {
    void *context;
    void (*fill)(void *context, int32_t x, int32_t y, uint32_t width, uint32_t height, unsigned colour);
    void (*text)(void *context, int32_t x, int32_t baseline, const char *bytes, uint32_t count,
                 unsigned face, unsigned colour);
    /* marked: selected. Only called with the pictures of the options. */
    void (*picture)(void *context, uint32_t image, int32_t x, int32_t y, uint32_t width, uint32_t height, int marked);
} amdt_plain_painter;

/* The pages for amdt_viewer_create_page(), with an amdt_plain_options as the
 * context; it and the faces must outlive the viewer. Only the sizes of the
 * blocks of the document stay, and the layouts of the last ones used: a page
 * changes inside while it is read, so one task at a time. */
extern const amdt_page_ops amdt_plain_ops;
/* How far the outline of the focus goes beyond the boxes of its target. */
#define AMDT_PLAIN_OUTLINE 2u
/* Draw the rectangle `part` of the document, moved by dx,dy. `focus`: the link
 * or code block to show as such, or 0. Needs memory for blocks that
 * were not in view; when that fails, part of it may be drawn. */
amdt_status amdt_plain_paint(const void *page, const amdt_plain_painter *painter, const amdt_page_rect *part,
                             int32_t dx, int32_t dy, const amdt_selection *selection, uint32_t focus);
/* The rows of the document whose look a position decides, when a selection
 * begins or ends there: those of its line, or of its table row. */
amdt_status amdt_plain_rows(const void *page, amdt_caret at, uint32_t *top, uint32_t *bottom);
#ifdef __cplusplus
}
#endif
#endif
