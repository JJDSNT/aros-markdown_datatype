/* The view of the native profile: amdt_plain.c drawn with graphics.library and
 * the bitmap fonts of the system. See view.h for what the caller holds, and
 * docs/native-graphics.md for the choices. */
#include <stdlib.h>
#include <string.h>

#include <exec/memory.h>
#include <cybergraphx/cybergraphics.h>
#include <diskfont/diskfont.h>
#include <dos/var.h>
#include <graphics/gfxmacros.h>
#include <graphics/layers.h>
#include <graphics/rpattr.h>
#include <graphics/view.h>

#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/cybergraphics.h>
#include <proto/diskfont.h>
#include <proto/graphics.h>
#include <proto/layers.h>

#include <aros/symbolsets.h>

#include "markdown_intern.h"
#include "amdt_controller.h"
#include "amdt_plain.h"
#include "amdt_textrows.h"
#ifdef AMDT_TEST_FAULTS
#include "memory_faults.h"
#endif

#include "viewpress.h"

ADD2LIBS("diskfont.library", 0, struct Library *, DiskfontBase)
/* Only for pictures on screens of true colour: without it, NULL, they go the
 * way of the other screens. */
struct Library *CyberGfxBase;

#if AROS_BIG_ENDIAN
#define PIXELS RECTFMT_ARGB32
#else
#define PIXELS RECTFMT_BGRA32
#endif

/* Layout is recursive, and GM_RENDER can come on the small stack of
 * input.device. */
#define VIEW_STACK (48 * 1024)
#define VIEW_LIMIT 4096

/* ---- fonts ---- */

struct Face
{
    struct TextFont *font;
    BOOL             twice; /* bold by drawing it again one pixel to the right */
    UBYTE            style; /* what the system adds, FSF_ITALIC */
    amdt_plain_face  metrics;
};

/* Used by all objects with the same font; the last one stays for the next. */
struct FaceSet
{
    ULONG            users;
    struct TextFont *user; /* open, so that its address is not used again */
    struct Face      face[AMDT_FACES];
};

struct MarkdownView
{
    const amdt_document *doc;
    amdt_viewer         *viewer;
    struct FaceSet      *set;
    amdt_plain_options   options;
    const amdt_pictures *pictures;
    struct Palette      *palette; /* for pictures, NULL = none drawn yet or not needed */
    BOOL                 cancellable;
    struct ColorMap     *cm;
    LONG                 pen[AMDT_COLOURS];
    UBYTE                owned[AMDT_COLOURS];
    ULONG                width, height;
    LONG                 top, left; /* scroll units, as last given to the viewer or taken from it */
    /* What the window shows, to move it when only the position changes. */
    BOOL                 shown;
    struct Layer        *layer;
    LONG                 x, y;
    ULONG                shown_x, shown_y;
    struct Look
    {
        BOOL               selected, caret;
        amdt_selection     selection;
        amdt_page_position at;
        ULONG              focus, pressed; /* outlined, and held down */
    }                    look;
};

static struct SignalSemaphore face_lock;
static struct FaceSet        *current;

static BOOL SameName(CONST_STRPTR a, CONST_STRPTR b)
{
    for (; *a && *b; a++, b++)
        if ((*a | 0x20) != (*b | 0x20))
            return FALSE;
    return *a == *b;
}

struct Choice
{
    struct AvailFonts *entry;
    ULONG              count;
};

/* The drawn (not scaled) font of a family whose height is nearest to `size`
 * within low..high. */
static struct TextAttr *Find(const struct Choice *all, CONST_STRPTR name, ULONG size, ULONG low, ULONG high, ULONG style)
{
    struct TextAttr *best = NULL;
    ULONG            i, far = 0;

    for (i = 0; i < all->count; i++)
    {
        struct TextAttr *attr = &all->entry[i].af_Attr;
        ULONG            d = attr->ta_YSize > size ? attr->ta_YSize - size : size - attr->ta_YSize;

        if (attr->ta_YSize < low || attr->ta_YSize > high || !(attr->ta_Flags & FPF_DESIGNED) ||
            (attr->ta_Flags & FPF_REMOVED) || (attr->ta_Style & (FSF_BOLD | FSF_ITALIC)) != style ||
            !SameName(attr->ta_Name, name))
            continue;
        if (!best || d < far)
        {
            best = attr;
            far  = d;
        }
    }
    return best;
}

static struct TextFont *Again(struct TextFont *font)
{
    struct TextAttr attr = { font->tf_Message.mn_Node.ln_Name, font->tf_YSize, font->tf_Style & ~FSF_TAGGED, font->tf_Flags };

    return attr.ta_Name ? OpenFont(&attr) : NULL;
}

static void Metrics(struct Face *face)
{
    struct TextFont *font = face->font;
    struct RastPort  rp;
    ULONG            i;

    InitRastPort(&rp);
    SetFont(&rp, font);
    for (i = 0; i < 256; i++)
    {
        UBYTE c = i;

        face->metrics.advance[i] = font->tf_Flags & FPF_PROPORTIONAL ? TextLength(&rp, &c, 1) : font->tf_XSize;
    }
    face->metrics.ascent  = font->tf_Baseline;
    face->metrics.descent = font->tf_YSize - font->tf_Baseline;
}

static void FreeSet(struct FaceSet *set)
{
    ULONG i;

    if (!set)
        return;
    for (i = 0; i < AMDT_FACES; i++)
        if (set->face[i].font)
            CloseFont(set->face[i].font);
    if (set->user)
        CloseFont(set->user);
    free(set);
}

/* A face of its own, or that of `from` with what is missing added. */
static void Fill(struct FaceSet *set, ULONG which, struct TextAttr *attr, ULONG from, BOOL bold, BOOL italic)
{
    struct Face *face = &set->face[which];

    if (attr && (face->font = OpenDiskFont(attr)))
    {
        Metrics(face);
        return;
    }
    *face      = set->face[from];
    face->font = Again(set->face[from].font);
    if (!face->font)
        return;
    if (bold && !(face->font->tf_Style & FSF_BOLD))
        face->twice = TRUE;
    if (italic && !(face->font->tf_Style & FSF_ITALIC))
        face->style = FSF_ITALIC;
}

/* Families with several sizes, for headings when the user's has none. */
static CONST_STRPTR const heading_families[] = { "helvetica.font", "arial.font", "times.font", NULL };
static CONST_STRPTR const fixed_families[]   = { "courier.font", "ttcourier.font", "topaz.font", "fixed.font", NULL };

static struct FaceSet *MakeSet(struct TextFont *user)
{
    struct FaceSet          *set = calloc(1, sizeof(*set));
    struct AvailFontsHeader *list = NULL;
    struct Choice            all = { NULL, 0 };
    struct TextAttr         *attr[3] = { NULL, NULL, NULL };
    CONST_STRPTR             name;
    LONG                     size = 4096, more;
    ULONG                    i, k, body;

    if (!set)
        return NULL;
    if (!(set->user = Again(user)) || !(set->face[AMDT_FACE_BODY].font = Again(user)))
    {
        FreeSet(set);
        return NULL;
    }
    Metrics(&set->face[AMDT_FACE_BODY]);
    name = set->user->tf_Message.mn_Node.ln_Name;
    body = set->user->tf_YSize;

    /* Without the list everything is made of the user's font. */
    for (i = 0; i < 4; i++)
    {
        if (!(list = AllocVec(size, MEMF_ANY | MEMF_CLEAR)))
            break;
        if (!(more = AvailFonts((STRPTR)list, size, AFF_MEMORY | AFF_DISK)))
        {
            all.entry = (struct AvailFonts *)(list + 1);
            all.count = list->afh_NumEntries;
            break;
        }
        FreeVec(list);
        list  = NULL;
        size += more + 512;
    }

    Fill(set, AMDT_FACE_BOLD, Find(&all, name, body, body, body, FSF_BOLD), AMDT_FACE_BODY, TRUE, FALSE);
    Fill(set, AMDT_FACE_ITALIC, Find(&all, name, body, body, body, FSF_ITALIC), AMDT_FACE_BODY, FALSE, TRUE);
    Fill(set, AMDT_FACE_BOLD_ITALIC, Find(&all, name, body, body, body, FSF_BOLD | FSF_ITALIC), AMDT_FACE_BOLD, TRUE, TRUE);

    if (set->user->tf_Flags & FPF_PROPORTIONAL)
        for (i = 0; !attr[0] && fixed_families[i]; i++)
            attr[0] = Find(&all, fixed_families[i], body, body * 3 / 4, body * 5 / 4, 0);
    Fill(set, AMDT_FACE_MONO, attr[0], AMDT_FACE_BODY, FALSE, FALSE);
    Fill(set, AMDT_FACE_MONO_BOLD, NULL, AMDT_FACE_MONO, TRUE, FALSE);

    /* About 2, 3/2 and 5/4 times the text; the first family that has the
     * largest gives all. A size not there is that of the next smaller one. */
    for (i = 0; ; i++)
    {
        CONST_STRPTR family = i ? heading_families[i - 1] : name;

        if (!family)
            break;
        attr[0] = Find(&all, family, body * 2, body * 8 / 5, body * 5 / 2, 0);
        attr[1] = Find(&all, family, body * 3 / 2, body * 5 / 4, body * 9 / 5, 0);
        attr[2] = Find(&all, family, body * 5 / 4, body + 1, body * 3 / 2, 0);
        if (attr[0])
            break;
    }
    for (k = 0; k < 3; k++)
    {
        Fill(set, AMDT_FACE_HEADING1 + k, attr[k], AMDT_FACE_BOLD, TRUE, FALSE);
        if (set->face[AMDT_FACE_HEADING1 + k].font && !(set->face[AMDT_FACE_HEADING1 + k].font->tf_Style & FSF_BOLD))
            set->face[AMDT_FACE_HEADING1 + k].twice = TRUE;
    }
    if (list)
        FreeVec(list);
    for (i = 0; i < AMDT_FACES; i++)
        if (!set->face[i].font)
        {
            FreeSet(set);
            return NULL;
        }
    return set;
}

/* On a process: it can read the disk. */
static struct FaceSet *AcquireFaces(struct TextFont *user)
{
    struct FaceSet *set;

    ObtainSemaphore(&face_lock);
    if (!current || current->user != user)
    {
        if ((set = MakeSet(user)))
        {
            if (current && !current->users)
                FreeSet(current);
            current = set;
        }
    }
    else
        set = current;
    if (set)
        set->users++;
    ReleaseSemaphore(&face_lock);
    return set;
}

static void ReleaseFaces(struct FaceSet *set)
{
    ObtainSemaphore(&face_lock);
    if (!--set->users && set != current)
        FreeSet(set);
    ReleaseSemaphore(&face_lock);
}

/* ---- colours ---- */

static const ULONG colours[AMDT_COLOURS] =
{
    [AMDT_COLOUR_BACK]      = 0xffffff, [AMDT_COLOUR_TEXT]      = 0x000000, [AMDT_COLOUR_HEADING]   = 0x102a4c,
    [AMDT_COLOUR_LINK]      = 0x0b57c4, [AMDT_COLOUR_LINE]      = 0xb0b0b0, [AMDT_COLOUR_CODE_BACK] = 0xececec,
    [AMDT_COLOUR_HEAD_BACK] = 0xdde4ee, [AMDT_COLOUR_MARK]      = 0x2f62a8, [AMDT_COLOUR_MARK_TEXT] = 0xffffff
};

/* Screens with few colours give several the same pen: nothing may then become
 * invisible. */
static BOOL ObtainPens(struct MarkdownView *view, struct Screen *screen)
{
    LONG *pen = view->pen;
    ULONG i;

    view->cm = screen->ViewPort.ColorMap;
    for (i = 0; i < AMDT_COLOURS; i++)
    {
        struct TagItem tags[] = { { OBP_Precision, PRECISION_EXACT }, { OBP_FailIfBad, FALSE }, { TAG_DONE, 0 } };
        ULONG          c = colours[i];

        pen[i] = ObtainBestPenA(view->cm, (c >> 16) * 0x01010101UL, (c >> 8 & 255) * 0x01010101UL, (c & 255) * 0x01010101UL, tags);
        if (pen[i] == -1)
            return FALSE;
        view->owned[i] = TRUE;
    }
    if (pen[AMDT_COLOUR_TEXT] == pen[AMDT_COLOUR_BACK])
        return FALSE;
    for (i = 0; i < AMDT_COLOURS; i++)
        if (pen[i] == pen[AMDT_COLOUR_BACK] && i != AMDT_COLOUR_BACK && i != AMDT_COLOUR_CODE_BACK &&
            i != AMDT_COLOUR_HEAD_BACK && i != AMDT_COLOUR_MARK_TEXT)
        {
            ReleasePen(view->cm, pen[i]);
            view->owned[i] = FALSE;
            pen[i]         = pen[AMDT_COLOUR_TEXT];
        }
    for (i = 0; i < AMDT_COLOURS; i++) /* a background as dark as its text */
        if ((i == AMDT_COLOUR_CODE_BACK || i == AMDT_COLOUR_HEAD_BACK) &&
            (pen[i] == pen[AMDT_COLOUR_TEXT] || pen[i] == pen[AMDT_COLOUR_LINK]))
        {
            ReleasePen(view->cm, pen[i]);
            view->owned[i] = FALSE;
            pen[i]         = pen[AMDT_COLOUR_BACK];
        }
    return pen[AMDT_COLOUR_MARK] != pen[AMDT_COLOUR_MARK_TEXT];
}

static void ReleasePens(struct MarkdownView *view)
{
    ULONG i;

    for (i = 0; i < AMDT_COLOURS; i++)
        if (view->owned[i])
            ReleasePen(view->cm, view->pen[i]);
}

/* The colours of pictures on a screen that shows pens: a cube of the primaries
 * in few levels, and an ordered pattern for what is between. */
struct Palette
{
    ULONG levels, depth;
    LONG  pen[216]; /* -1 = not obtained yet */
    UBYTE level[16][256];
};

static const UBYTE pattern[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };

static void FreePalette(struct MarkdownView *view)
{
    ULONG i;

    if (!view->palette)
        return;
    for (i = 0; i < 216; i++)
        if (view->palette->pen[i] != -1)
            ReleasePen(view->cm, view->palette->pen[i]);
    free(view->palette);
}

static struct Palette *GetPalette(struct MarkdownView *view, struct BitMap *bitmap)
{
    struct Palette *p = view->palette;
    ULONG           depth, i, v;

    if (p || !(p = malloc(sizeof(*p))))
        return p;
    depth     = GetBitMapAttr(bitmap, BMA_DEPTH);
    p->levels = depth >= 8 ? 6 : depth >= 6 ? 4 : depth >= 4 ? 3 : 2;
    for (i = 0; i < 216; i++)
        p->pen[i] = -1;
    for (i = 0; i < 16; i++)
        for (v = 0; v < 256; v++)
            p->level[i][v] = (v * (p->levels - 1) * 16 + pattern[i] * 255 + 127) / (255 * 16);
    return view->palette = p;
}

static UBYTE PicturePen(struct MarkdownView *view, struct Palette *p, ULONG r, ULONG g, ULONG b)
{
    LONG *pen = &p->pen[(r * p->levels + g) * p->levels + b];

    if (*pen == -1)
    {
        struct TagItem tags[] = { { OBP_Precision, PRECISION_IMAGE }, { OBP_FailIfBad, FALSE }, { TAG_DONE, 0 } };
        ULONG          unit = 0xffffffffUL / (p->levels - 1);

        *pen = ObtainBestPenA(view->cm, r * unit, g * unit, b * unit, tags);
        if (*pen == -1)
            return view->pen[AMDT_COLOUR_BACK];
    }
    return *pen;
}

/* ---- one operation, on its own stack ---- */

struct Operation
{
    amdt_status        (*run)(struct Operation *);
    struct MarkdownView *view;
    struct RastPort     *rp;
    LONG                 top, left, x, y;
    ULONG                width, height;
    BOOL                 update;
    const amdt_pictures *pictures;
    enum ViewInput       input;
    amdt_selection      *place;
    ULONG                heading;
    const amdt_viewer_history *history;
    amdt_viewer_history *left_as;
    struct ViewResult   *result;
    amdt_status          status;
};

static void Enter(struct Operation *op)
{
    op->status = op->run(op);
}

static amdt_status Run(struct Operation *op)
{
    UBYTE                 *stack = AllocVec(VIEW_STACK, MEMF_ANY);
    struct StackSwapStruct swap;
    struct StackSwapArgs   args;

    if (!stack)
        return AMDT_OUT_OF_MEMORY;
#ifdef AMDT_TEST_FAULTS
    memset(stack, 0xA5, VIEW_STACK);
#endif
    swap.stk_Lower   = stack;
    swap.stk_Upper   = stack + VIEW_STACK;
    swap.stk_Pointer = swap.stk_Upper;
    args.Args[0]     = (IPTR)op;
    NewStackSwap(&swap, (APTR)Enter, &args);
#ifdef AMDT_TEST_FAULTS
    {
        ULONG unused = 0;

        while (unused < VIEW_STACK && stack[unused] == 0xA5)
            unused++;
        MemoryStackUsed(VIEW_STACK - unused);
    }
#endif
    FreeVec(stack);
    return op->status;
}

/* ---- the view ---- */

static int Pause(void *context)
{
    struct MarkdownView *view = context;

    return view->cancellable && (SetSignal(0, 0) & SIGBREAKF_CTRL_C) != 0;
}

static void MoveTo(struct MarkdownView *view, LONG top, LONG left)
{
    if (top == view->top && left == view->left)
        return; /* keeps positions between units, as after a link */
    view->top  = top;
    view->left = left;
    amdt_viewer_scroll(view->viewer, left > 0 ? left * VIEW_HORIZ_UNIT : 0, top > 0 ? top * VIEW_VERT_UNIT : 0);
}

static void Publish(struct MarkdownView *view)
{
    struct ViewRange range;

    ViewGetRange(view, &range);
    view->top  = range.top;
    view->left = range.left;
}

static void SetPictures(struct MarkdownView *view, const amdt_pictures *pictures)
{
    view->pictures = view->options.pictures = pictures;
}

static amdt_status DoLayout(struct Operation *op)
{
    struct MarkdownView *view = op->view;
    amdt_status          status;

    if (view->viewer)
    {
        const amdt_pictures *before = view->pictures;

        MoveTo(view, op->top, op->left);
        SetPictures(view, op->pictures);
        status = AMDT_OK;
        if (before != op->pictures && op->width == view->width)
        {
            status = amdt_viewer_refresh(view->viewer);
            /* What the caller asked for is now where the page has it. */
            if (status == AMDT_OK)
                Publish(view);
        }
        if (status == AMDT_OK)
            status = amdt_viewer_resize(view->viewer, op->width, op->height);
        if (status != AMDT_OK)
            SetPictures(view, before);
    }
    else
    {
        SetPictures(view, op->pictures);
        status = amdt_viewer_create_page(view->doc, &amdt_plain_ops, &view->options, op->width, op->height, &view->viewer);
        if (status == AMDT_OK)
            MoveTo(view, op->top, op->left);
    }
    if (status == AMDT_OK)
    {
        view->width  = op->width;
        view->height = op->height;
        view->shown  = FALSE;
        Publish(view);
    }
    return status;
}

/* The same switch as in the other profiles: no fonts, no view. */
static BOOL Refused(void)
{
    char value[8];

    return GetVar("MarkdownFonts", value, sizeof(value), 0) == 4 && !memcmp(value, "none", 4);
}

amdt_status ViewLayout(struct MarkdownView **place, const amdt_document *doc, const amdt_pictures *pictures, struct Screen *screen,
                       struct TextFont *font, LONG top, LONG left, ULONG width, ULONG height, BOOL cancellable)
{
    struct MarkdownView *view = *place;
    struct Operation     op;
    amdt_status          status;
    ULONG                i;

    if (!screen || !font || !width || !height || width > VIEW_LIMIT || height > VIEW_LIMIT)
        return AMDT_LIMIT;
    if (view && view->set->user != font)
    {
        ViewFree(view);
        *place = view = NULL;
    }
    if (!view)
    {
        if (Refused())
            return AMDT_LIMIT;
        if (!(view = calloc(1, sizeof(*view))))
            return AMDT_OUT_OF_MEMORY;
        view->doc = doc;
        if (!ObtainPens(view, screen) || !(view->set = AcquireFaces(font)))
        {
            ViewFree(view);
            return AMDT_LIMIT;
        }
        for (i = 0; i < AMDT_FACES; i++)
            view->options.face[i] = &view->set->face[i].metrics;
        view->options.cancel         = Pause;
        view->options.cancel_context = view;
    }

    memset(&op, 0, sizeof(op));
    op.run    = DoLayout;
    op.view   = view;
    op.top    = top;
    op.left   = left;
    op.width  = width;
    op.height = height;
    op.pictures = pictures;
    view->cancellable = cancellable;
    status = Run(&op);
    view->cancellable = FALSE;

    if (status != AMDT_OK && !*place)
    {
        ViewFree(view);
        view = NULL;
    }
    *place = view;
    return status;
}

void ViewFree(struct MarkdownView *view)
{
    if (!view)
        return;
    amdt_viewer_free(view->viewer);
    if (view->set)
        ReleaseFaces(view->set);
    FreePalette(view);
    ReleasePens(view);
    free(view);
}

void ViewGetRange(struct MarkdownView *view, struct ViewRange *range)
{
    amdt_viewer_state state;
    LONG              last;

    amdt_viewer_state_get(view->viewer, &state);
    range->visible  = state.height / VIEW_VERT_UNIT;
    range->total    = (state.height + state.max_y + VIEW_VERT_UNIT - 1) / VIEW_VERT_UNIT;
    range->hvisible = state.width / VIEW_HORIZ_UNIT;
    range->htotal   = (state.width + state.max_x + VIEW_HORIZ_UNIT - 1) / VIEW_HORIZ_UNIT;
    if (!state.max_y)
        range->total = range->visible;
    if (!state.max_x)
        range->htotal = range->hvisible;
    last        = range->total - range->visible;
    range->top  = state.scroll_y / VIEW_VERT_UNIT;
    if (range->top > last || (state.max_y && state.scroll_y == state.max_y))
        range->top = last;
    last        = range->htotal - range->hvisible;
    range->left = state.scroll_x / VIEW_HORIZ_UNIT;
    if (range->left > last || (state.max_x && state.scroll_x == state.max_x))
        range->left = last;
}

ULONG ViewMissing(struct MarkdownView *view)
{
    return amdt_text_missing(view->doc);
}

/* ---- drawing ---- */

struct Canvas
{
    struct MarkdownView *view;
    struct RastPort     *rp;
    LONG                 left, top, right, bottom; /* inclusive */
    const struct Face   *face;
    LONG                 pen;
    BOOL                 failed; /* no memory for a picture */
};

static void SetPen(struct Canvas *c, unsigned colour)
{
    LONG pen = c->view->pen[colour];

    if (pen != c->pen)
        SetAPen(c->rp, c->pen = pen);
}

static void DrawFill(void *context, int32_t x, int32_t y, uint32_t width, uint32_t height, unsigned colour)
{
    struct Canvas *c = context;
    LONG           right = x + (LONG)width - 1, bottom = y + (LONG)height - 1;

    if (x < c->left)
        x = c->left;
    if (y < c->top)
        y = c->top;
    if (right > c->right)
        right = c->right;
    if (bottom > c->bottom)
        bottom = c->bottom;
    if (x > right || y > bottom)
        return;
    SetPen(c, colour);
    RectFill(c->rp, x, y, right, bottom);
}

/* The clip region cuts what is not whole; coordinates are 16 bits wide, so
 * what is far outside is left out here. */
static void DrawText(void *context, int32_t x, int32_t baseline, const char *bytes, uint32_t count, unsigned which, unsigned colour)
{
    struct Canvas     *c = context;
    const struct Face *face = &c->view->set->face[which];
    ULONG              pass;

    if (x > c->right || baseline - face->metrics.ascent > c->bottom || baseline + face->metrics.descent <= c->top)
        return;
    while (count && x + (LONG)face->metrics.advance[(UBYTE)*bytes] < c->left - 64)
    {
        x += face->metrics.advance[(UBYTE)*bytes++];
        count--;
    }
    if (!count)
        return;
    SetPen(c, colour);
    if (face != c->face)
    {
        SetFont(c->rp, face->font);
        SetSoftStyle(c->rp, face->style, FSF_ITALIC | FSF_BOLD | FSF_UNDERLINED);
        c->face = face;
    }
    for (pass = 0; pass <= (face->twice ? 1 : 0); pass++)
    {
        Move(c->rp, x + pass, baseline);
        Text(c->rp, bytes, count);
    }
}

#define BAND 16 /* rows of a picture drawn at a time */

static ULONG Over(ULONG pixel, BOOL marked)
{
    ULONG rest = 255 - (pixel >> 24);

    pixel += rest << 16 | rest << 8 | rest; /* premultiplied, over white */
    if (marked)
        pixel = ((pixel & 0xfefefe) >> 1) + ((colours[AMDT_COLOUR_MARK] & 0xfefefe) >> 1);
    return pixel | 0xff000000UL;
}

static void DrawPicture(void *context, uint32_t image, int32_t x, int32_t y, uint32_t width, uint32_t height, int marked)
{
    struct Canvas       *c = context;
    struct MarkdownView *view = c->view;
    const amdt_pictures *from = view->pictures;
    struct BitMap       *bitmap = c->rp->BitMap;
    LONG                 x1 = x < c->left ? c->left : x, x2 = x + (LONG)width - 1;
    LONG                 y1 = y < c->top ? c->top : y, y2 = y + (LONG)height - 1;
    struct Palette      *palette = NULL;
    uint32_t            *row;
    UBYTE               *band;
    ULONG                wide, i, n = 0;

    if (x2 > c->right)
        x2 = c->right;
    if (y2 > c->bottom)
        y2 = c->bottom;
    if (x1 > x2 || y1 > y2)
        return;
    if (!CyberGfxBase || !GetCyberMapAttr(bitmap, CYBRMATTR_ISCYBERGFX) || GetCyberMapAttr(bitmap, CYBRMATTR_DEPTH) < 15)
        palette = GetPalette(view, bitmap);
    wide = palette ? (x2 - x1 + 16) & ~15UL : (ULONG)(x2 - x1 + 1) * 4;
    row  = malloc(width * 4);
    band = malloc(wide * BAND);
    if (!row || !band || (!palette && !CyberGfxBase))
        c->failed = TRUE;
    else
        for (; y1 <= y2; y1++)
        {
            from->row(from->context, image, width, height, y1 - y, row);
            if (palette)
            {
                UBYTE *out = band + n * wide;

                for (i = x1 - x; i <= (ULONG)(x2 - x); i++)
                {
                    ULONG        pixel = Over(row[i], marked);
                    const UBYTE *level = palette->level[((y1 - y) & 3) * 4 + (i & 3)];

                    *out++ = PicturePen(view, palette, level[pixel >> 16 & 255], level[pixel >> 8 & 255], level[pixel & 255]);
                }
            }
            else
            {
                ULONG *out = (ULONG *)(band + n * wide);

                for (i = x1 - x; i <= (ULONG)(x2 - x); i++)
                    *out++ = Over(row[i], marked);
            }
            if (++n < BAND && y1 < y2)
                continue;
            if (palette)
                WriteChunkyPixels(c->rp, x1, y1 - n + 1, x2, y1, band, wide);
            else
                WritePixelArray(band, 0, 0, wide, c->rp, x1, y1 - n + 1, x2 - x1 + 1, n, PIXELS);
            n = 0;
        }
    free(band);
    free(row);
}

static struct Region *Clip(struct Layer *layer, struct Region *region)
{
    BOOL           updating = (layer->Flags & LAYERUPDATING) != 0;
    struct Region *old;

    if (updating)
        EndUpdate(layer, FALSE);
    old = InstallClipRegion(layer, region);
    if (updating)
        BeginUpdate(layer);
    return old;
}

static amdt_status Paint(struct Operation *op, const amdt_viewer_state *at, struct Canvas *canvas, LONG from, LONG rows)
{
    struct MarkdownView *view    = op->view;
    amdt_plain_painter   painter = { canvas, DrawFill, DrawText, DrawPicture };
    amdt_page_rect       part    = { at->scroll_x, at->scroll_y + from, view->width, rows };
    struct Rectangle     box     = { op->x, op->y + from, op->x + view->width - 1, op->y + from + rows - 1 };
    struct Region       *clip    = NewRegion(), *old;
    amdt_status          status;

    if (!clip || !OrRectRegion(clip, &box))
    {
        if (clip)
            DisposeRegion(clip);
        return AMDT_OUT_OF_MEMORY;
    }
    canvas->left   = box.MinX;
    canvas->top    = box.MinY;
    canvas->right  = box.MaxX;
    canvas->bottom = box.MaxY;
    old    = Clip(op->rp->Layer, clip);
    status = amdt_plain_paint(amdt_viewer_page_of(view->viewer, &amdt_plain_ops), &painter, &part,
                              op->x - (LONG)at->scroll_x, op->y - (LONG)at->scroll_y,
                              amdt_viewer_selection(view->viewer), view->look.focus);
    if (status == AMDT_OK && canvas->failed)
        status = AMDT_OUT_OF_MEMORY;
    if (status == AMDT_OK && view->look.caret)
    {
        amdt_page_rect r;

        if (amdt_plain_ops.caret_rect(amdt_viewer_page_of(view->viewer, &amdt_plain_ops), view->look.at, &r) == AMDT_OK)
            DrawFill(canvas, op->x + (LONG)r.x - (LONG)at->scroll_x, op->y + (LONG)r.y - (LONG)at->scroll_y,
                     r.width, r.height, AMDT_COLOUR_TEXT);
    }
    if (status == AMDT_OK)
        DrawPressed(view->viewer, op->rp, op->x, op->y, canvas->left, canvas->top, canvas->right, canvas->bottom);
    Clip(op->rp->Layer, old);
    DisposeRegion(clip);
    return status;
}

/* The rows of the window between two that changed, in `from` and `to`; both
 * are of the document. */
struct Rows
{
    ULONG from, to;
    BOOL  all;
};

static void AddRows(struct Rows *rows, ULONG from, ULONG to)
{
    if (rows->from > from)
        rows->from = from;
    if (rows->to < to)
        rows->to = to;
}

static void AddCaret(const void *page, struct Rows *rows, amdt_caret at)
{
    uint32_t from, to;

    if (amdt_plain_rows(page, at, &from, &to) == AMDT_OK)
        AddRows(rows, from, to);
    else
        rows->all = TRUE;
}

static void AddTarget(const void *page, struct Rows *rows, ULONG node)
{
    amdt_page_rect r[8];
    uint32_t       i, n;

    if (!node)
        return;
    if (amdt_plain_ops.target(page, node, r, 8, &n) != AMDT_OK || n > 8)
        rows->all = TRUE;
    else
        for (i = 0; i < n; i++)
            AddRows(rows, r[i].y > AMDT_PLAIN_OUTLINE ? r[i].y - AMDT_PLAIN_OUTLINE : 0,
                    r[i].y + r[i].height + AMDT_PLAIN_OUTLINE);
}

static BOOL SameCaret(amdt_caret a, amdt_caret b)
{
    return a.node == b.node && a.offset == b.offset;
}

/* Takes the look of now, and tells which rows it changes. */
static void Look(struct MarkdownView *view, struct Rows *rows)
{
    const void           *page = amdt_viewer_page_of(view->viewer, &amdt_plain_ops);
    const amdt_selection *s    = amdt_viewer_selection(view->viewer);
    struct Look           old  = view->look, *now = &view->look;

    memset(now, 0, sizeof(*now));
    if ((now->selected = s != NULL))
        now->selection = *s;
    now->focus   = amdt_viewer_outlined(view->viewer);
    now->pressed = amdt_viewer_pressed(view->viewer);
    now->caret = !now->selected && amdt_viewer_caret_get(view->viewer, &now->at) == AMDT_OK;

    rows->from = 0xffffffff;
    rows->to   = 0;
    rows->all  = FALSE;
    if (!view->shown)
        return;
    if (old.selected != now->selected)
    {
        AddCaret(page, rows, (old.selected ? &old : now)->selection.start);
        AddCaret(page, rows, (old.selected ? &old : now)->selection.end);
    }
    else if (now->selected)
    {
        if (!SameCaret(old.selection.start, now->selection.start))
        {
            AddCaret(page, rows, old.selection.start);
            AddCaret(page, rows, now->selection.start);
        }
        if (!SameCaret(old.selection.end, now->selection.end))
        {
            AddCaret(page, rows, old.selection.end);
            AddCaret(page, rows, now->selection.end);
        }
    }
    if (old.focus != now->focus)
    {
        AddTarget(page, rows, old.focus);
        AddTarget(page, rows, now->focus);
    }
    if (old.pressed != now->pressed)
    {
        AddTarget(page, rows, old.pressed);
        AddTarget(page, rows, now->pressed);
    }
    if (old.caret != now->caret || (now->caret && memcmp(&old.at, &now->at, sizeof(old.at))))
    {
        if (old.caret)
            AddCaret(page, rows, (amdt_caret){ old.at.scope, old.at.position.stop });
        if (now->caret)
            AddCaret(page, rows, (amdt_caret){ now->at.scope, now->at.position.stop });
    }
}

static amdt_status DoDraw(struct Operation *op)
{
    struct MarkdownView *view = op->view;
    struct Rows          rows;
    struct RastPort     *rp   = op->rp;
    struct Canvas        canvas = { view, rp, 0, 0, 0, 0, NULL, -1, FALSE };
    amdt_viewer_state    at;
    IPTR                 apen, bpen, mode, font;
    LONG                 moved, height = view->height;
    amdt_status          status;

    MoveTo(view, op->top, op->left);
    amdt_viewer_state_get(view->viewer, &at);
    Look(view, &rows);
    GetRPAttrs(rp, RPTAG_APen, (IPTR)&apen, RPTAG_BPen, (IPTR)&bpen, RPTAG_DrMd, (IPTR)&mode, RPTAG_Font, (IPTR)&font, TAG_DONE);
    SetDrMd(rp, JAM1);

    moved = (LONG)at.scroll_y - (LONG)view->shown_y;
    if (op->update && view->shown && !rows.all && view->layer == rp->Layer && view->x == op->x && view->y == op->y &&
        view->shown_x == at.scroll_x && moved < height && moved > -height && !(rp->Layer->Flags & LAYERUPDATING))
    {
        /* The superclass set GMORE_SCROLLRASTER: Intuition repairs what was
         * hidden. */
        status = AMDT_OK;
        if (moved)
        {
            SetBPen(rp, view->pen[AMDT_COLOUR_BACK]);
            ScrollRaster(rp, 0, moved, op->x, op->y, op->x + view->width - 1, op->y + height - 1);
            status = moved > 0 ? Paint(op, &at, &canvas, height - moved, moved) : Paint(op, &at, &canvas, 0, -moved);
        }
        if (rows.from < at.scroll_y)
            rows.from = at.scroll_y;
        if (rows.to > at.scroll_y + height)
            rows.to = at.scroll_y + height;
        if (status == AMDT_OK && rows.from < rows.to)
            status = Paint(op, &at, &canvas, rows.from - at.scroll_y, rows.to - rows.from);
    }
    else
        status = Paint(op, &at, &canvas, 0, height);

    if (canvas.face)
        SetSoftStyle(rp, FS_NORMAL, FSF_ITALIC | FSF_BOLD | FSF_UNDERLINED);
    SetFont(rp, (struct TextFont *)font);
    SetABPenDrMd(rp, apen, bpen, mode);
    view->shown   = status == AMDT_OK;
    view->layer   = rp->Layer;
    view->x       = op->x;
    view->y       = op->y;
    view->shown_x = at.scroll_x;
    view->shown_y = at.scroll_y;
    return status;
}

amdt_status ViewDraw(struct MarkdownView *view, struct RastPort *rp, LONG x, LONG y, LONG top, LONG left, BOOL update)
{
    struct Operation op;

    if (!rp->Layer)
        return AMDT_OK;
    memset(&op, 0, sizeof(op));
    op.run    = DoDraw;
    op.view   = view;
    op.rp     = rp;
    op.x      = x;
    op.y      = y;
    op.top    = top;
    op.left   = left;
    op.update = update;
    return Run(&op);
}

/* ---- input ---- */

#include "viewinput.h"

/* ---- the module ---- */

static int ViewInit(struct Library *base)
{
    InitSemaphore(&face_lock);
    CyberGfxBase = OpenLibrary("cybergraphics.library", 0);
    return TRUE;
}

/* No object is left. */
static int ViewExpunge(struct Library *base)
{
    FreeSet(current);
    current = NULL;
    if (CyberGfxBase)
        CloseLibrary(CyberGfxBase);
    return TRUE;
}

ADD2INITLIB(ViewInit, 0)
ADD2EXPUNGELIB(ViewExpunge, 0)
