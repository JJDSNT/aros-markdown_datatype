#ifndef MARKDOWN_VIEW_H
#define MARKDOWN_VIEW_H

#include <exec/types.h>
#include <graphics/rastport.h>
#include <intuition/screens.h>

#include "amdt.h"
#include "amdt_controller.h"
#include "amdt_action.h"
#include "amdt_picture.h"

/* The view of one object: the portable viewer, drawn by Cairo (view.c) or by
 * graphics.library (gfxview.c, which needs no semaphore but for its fonts).
 *
 * The caller holds the object's si_Lock exclusively in every call. Inside,
 * one semaphore for all objects surrounds each use of the graphics libraries,
 * which then run on a stack allocated for the call. Order of locks: si_Lock,
 * then that semaphore. Positions are in scroll units, sizes in pixels.
 *
 * A call that met a refused allocation fails, even if the libraries reported
 * success: HarfBuzz would otherwise show wrong text as good. The view must
 * then be freed; the fonts it used are not given to another view. */
struct MarkdownView;

#define VIEW_VERT_UNIT  18
#define VIEW_HORIZ_UNIT 8

struct ViewRange
{
    LONG top, visible, total;
    LONG left, hvisible, htotal;
};

enum ViewInput { VIEW_DOWN, VIEW_WORD, VIEW_MOVE, VIEW_TICK, VIEW_UP, VIEW_CANCEL, VIEW_CLEAR,
                 VIEW_HOVER,                /* the pointer moved without a button; -1,-1 = it left */
                 VIEW_NEXT, VIEW_PREVIOUS,  /* link or code block */
                 VIEW_OPEN,                 /* it: follow the link, copy the code */
                 VIEW_BACK,                 /* where the last link was followed, or a page up */
                 VIEW_STEP, VIEW_LINE,      /* extend the selection, x = -1 or 1 */
                 VIEW_ALL,
                 VIEW_SHOW };               /* only by ViewShow() */

/* What an input event asks of the caller. text is UTF-8, freed with free(). */
struct ViewResult
{
    BOOL            redraw, scrolled;
    char           *text;
    ULONG           length;
    amdt_navigation link;   /* that was followed; document NULL = none */
    ULONG           target; /* link or code block pressed, under the pointer or in focus, 0 = none */
};

/* On a process: it can load fonts. Creates *view or changes its size, and
 * moves it to top/left first. AMDT_CANCELLED keeps the former state. Any
 * other failure means that this document, screen or system has no rich view
 * now: free the view and show text. pictures: what there is of them, or NULL;
 * another address than before has them all measured again. It must live until a
 * later layout is done with another one, or the view is freed. */
amdt_status ViewLayout(struct MarkdownView **view, const amdt_document *doc, const amdt_pictures *pictures, struct Screen *screen,
                       struct TextFont *font, LONG top, LONG left, ULONG width, ULONG height, BOOL cancellable);
void        ViewFree(struct MarkdownView *view);
void        ViewGetRange(struct MarkdownView *view, struct ViewRange *range);
/* update: the window still shows what the last call drew. */
amdt_status ViewDraw(struct MarkdownView *view, struct RastPort *rp, LONG x, LONG y, LONG top, LONG left, BOOL update);
amdt_status ViewHandle(struct MarkdownView *view, enum ViewInput input, LONG x, LONG y, struct ViewResult *result);
/* A document that is shown again: how it was left. ViewArrive() after
 * ViewLayout(); history NULL: at this heading, 0 = the start. */
void        ViewHistory(struct MarkdownView *view, amdt_viewer_history *history);
amdt_status ViewArrive(struct MarkdownView *view, ULONG heading, const amdt_viewer_history *history);
BOOL        ViewCanBack(struct MarkdownView *view);
/* Where a search goes on from, and showing and selecting what it found. */
amdt_status ViewPlace(struct MarkdownView *view, amdt_selection *place);
amdt_status ViewShow(struct MarkdownView *view, const amdt_selection *found, struct ViewResult *result);
/* Characters that the fonts lack, shown by a mark. */
ULONG       ViewMissing(struct MarkdownView *view);
/* The selected text, or *text = NULL without a selection. */
amdt_status ViewSelection(struct MarkdownView *view, char **text, ULONG *length);

#endif
