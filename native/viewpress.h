/* The target that a press holds down, in inverted colours as Intuition does with
 * GADGHCOMP. For both renderers, over what was just drawn in the rectangle
 * left, top, right, bottom (inclusive); x and y are where the view begins. */
#include <graphics/rpattr.h>
#include <proto/graphics.h>

static void DrawPressed(amdt_viewer *viewer, struct RastPort *rp, LONG x, LONG y, LONG left, LONG top, LONG right, LONG bottom)
{
    amdt_page_rect    box[16];
    amdt_viewer_state at;
    uint32_t          i, count;
    IPTR              mode;

    if (!amdt_viewer_pressed(viewer) || amdt_viewer_pressed_boxes(viewer, box, 16, &count) != AMDT_OK)
        return;
    amdt_viewer_state_get(viewer, &at);
    GetRPAttrs(rp, RPTAG_DrMd, (IPTR)&mode, TAG_DONE);
    SetDrMd(rp, COMPLEMENT);
    for (i = 0; i < count && i < 16; i++)
    {
        LONG x1 = x + (LONG)box[i].x - (LONG)at.scroll_x, y1 = y + (LONG)box[i].y - (LONG)at.scroll_y;
        LONG x2 = x1 + (LONG)box[i].width - 1, y2 = y1 + (LONG)box[i].height - 1;

        if (x1 < left)
            x1 = left;
        if (y1 < top)
            y1 = top;
        if (x2 > right)
            x2 = right;
        if (y2 > bottom)
            y2 = bottom;
        if (x1 <= x2 && y1 <= y2)
            RectFill(rp, x1, y1, x2, y2);
    }
    SetDrMd(rp, mode);
}
