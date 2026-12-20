/* The rich view of a Markdown object. See view.h for the rules. */
#include <stdlib.h>
#include <string.h>

#include <exec/memory.h>
#include <exec/semaphores.h>
#include <exec/tasks.h>
#include <dos/dos.h>
#include <dos/var.h>
#include <cybergraphx/cybergraphics.h>

#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/cybergraphics.h>

#include <aros/symbolsets.h>

#include <cairo.h>

#include "amdt_textrows.h"
#include "amdt_viewer_bidi.h"
#include "libc.h"
#include "memory_faults.h"
#include "view.h"

ADD2LIBS("cybergraphics.library", 0, struct Library *, CyberGfxBase)

/* Cairo's words are in the byte order of the machine. */
#if AROS_BIG_ENDIAN
#define CAIRO_PIXELS RECTFMT_ARGB32
#else
#define CAIRO_PIXELS RECTFMT_BGRA32
#endif

#define VIEW_STACK (128 * 1024)
#define VIEW_LIMIT 4096 /* of one picture side */
#define MIN_DEPTH  15

/* ---- fonts, shared by all objects ---- */

enum { REGULAR, BOLD, ITALIC, BOLD_ITALIC, MONO, HEADING1, HEADING2, FACES };

static const UBYTE face_size[FACES] = { 16, 16, 16, 16, 15, 28, 21 };
static const char *const family[][FACES] =
{
    { "DejaVuSans.ttf", "DejaVuSans-Bold.ttf", "DejaVuSans-Oblique.ttf", "DejaVuSans-BoldOblique.ttf",
      "DejaVuSansMono.ttf", "DejaVuSans-Bold.ttf", "DejaVuSans-Bold.ttf" },
    { "VeraSans.ttf", "VeraSansBold.ttf", "VeraSansItalic.ttf", "VeraSansBoldItalic.ttf",
      "VeraMono.ttf", "VeraSansBold.ttf", "VeraSansBold.ttf" }
};
#define DEFAULT_FONTS "FONTS:TrueType"
#define FONTS_VAR     "MarkdownFonts" /* another directory, or "none" for text only */

struct FontSet
{
    ULONG            users;
    BOOL             spoiled; /* used while memory was refused: not for new views */
    amdt_cairo_font *face[FACES];
    amdt_cairo_fonts fonts;
    char             directory[256];
};

static struct SignalSemaphore font_lock;   /* current and users; held while loading */
static struct SignalSemaphore render_lock; /* every use of Cairo, HarfBuzz, FreeType */
static struct FontSet        *current;

struct MarkdownView
{
    const amdt_document *doc;
    struct FontSet      *set;
    amdt_viewer         *viewer;
    ULONG                width, height;
    LONG                 top, left; /* the units last seen or given */
    BOOL                 cancellable;
    ULONG                pauses;
};

/* ---- one operation on the libraries, on its own stack ---- */

struct Operation
{
    amdt_status        (*run)(struct Operation *);
    struct MarkdownView *view;
    struct FontSet      *set;
    LONG                 top, left, x, y;
    ULONG                width, height;
    enum ViewInput       input;
    struct ViewResult   *result;
    amdt_cairo_bitmap   *bitmap;
    UBYTE               *bytes[FACES];
    ULONG                length[FACES];
    amdt_status          status;
};

static void Enter(struct Operation *op)
{
    op->status = op->run(op);
}

static amdt_status Run(struct Operation *op)
{
    struct FontSet *set = op->set ? op->set : op->view->set;
    UBYTE          *stack = AllocVec(VIEW_STACK, MEMF_ANY);
    ULONG           refused;

    if (!stack)
        return AMDT_OUT_OF_MEMORY;
#ifdef AMDT_TEST_FAULTS
    memset(stack, 0xA5, VIEW_STACK);
#endif

    ObtainSemaphore(&render_lock);
    if (set->spoiled)
        op->status = AMDT_OUT_OF_MEMORY;
    else
    {
        struct StackSwapStruct swap;
        struct StackSwapArgs   args;

        swap.stk_Lower   = stack;
        swap.stk_Upper   = stack + VIEW_STACK;
        swap.stk_Pointer = swap.stk_Upper;
        args.Args[0]     = (IPTR)op;
        refused = memory_refused;
        NewStackSwap(&swap, (APTR)Enter, &args);
        if (memory_refused != refused)
        {
            set->spoiled = TRUE;
            op->status   = AMDT_OUT_OF_MEMORY;
        }
    }
    ReleaseSemaphore(&render_lock);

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

/* Called between pieces of work, never from inside a library: other objects
 * may draw now, so a long layout does not hold them up. */
static int Pause(void *context)
{
    struct MarkdownView *view = context;

    /* Called at least once for every line, which takes microseconds, as do
     * the calls below. */
    if (view->pauses++ % 16)
        return 0;
    ReleaseSemaphore(&render_lock);
    ObtainSemaphore(&render_lock);
    /* Not cleared here: the layout process clears it before a restart. */
    return view->cancellable && (SetSignal(0, 0) & SIGBREAKF_CTRL_C);
}

/* ---- fonts ---- */

static void FreeSet(struct FontSet *set)
{
    ULONG i;

    if (!set)
        return;
    ObtainSemaphore(&render_lock);
    for (i = 0; i < FACES; i++)
        amdt_cairo_font_free(set->face[i]);
    ReleaseSemaphore(&render_lock);
    free(set);
}

/* Also draws a little: the libraries set themselves up on first use, partly
 * with DOS calls, which later callers such as input.device cannot make. */
static amdt_status CreateFonts(struct Operation *op)
{
    static const char    sample[] = "a **b** `c`\n";
    struct FontSet      *set = op->set;
    amdt_document       *doc = NULL;
    amdt_viewer         *viewer = NULL;
    amdt_cairo_bitmap   *bitmap = NULL;
    amdt_status          status = AMDT_OK;
    ULONG                i;

    for (i = 0; i < FACES && status == AMDT_OK; i++)
        if (op->bytes[i])
            status = amdt_cairo_font_create(op->bytes[i], op->length[i], 0, face_size[i], &set->face[i]);
    if (status != AMDT_OK)
        return status;
    set->fonts.regular     = set->face[REGULAR];
    set->fonts.bold        = set->face[BOLD];
    set->fonts.italic      = set->face[ITALIC];
    set->fonts.bold_italic = set->face[BOLD_ITALIC];
    set->fonts.mono        = set->face[MONO];
    set->fonts.headings[0] = set->face[HEADING1];
    set->fonts.headings[1] = set->face[HEADING2];

    status = amdt_text_parse(sample, sizeof(sample) - 1, &doc);
    if (status == AMDT_OK)
        status = amdt_viewer_create_bidi(doc, &set->fonts, 64, 32, NULL, &viewer);
    if (status == AMDT_OK)
        status = amdt_viewer_render(viewer, 1, &bitmap);
    amdt_cairo_bitmap_free(bitmap);
    amdt_viewer_free(viewer);
    amdt_free(doc);
    return status;
}

/* FALSE if the file is there but cannot be loaded. A font that does not exist
 * is replaced by the regular one; with a set that lacks one for any other
 * reason, every later document would look wrong. */
static BOOL LoadFile(CONST_STRPTR directory, CONST_STRPTR name, UBYTE **place, ULONG *length)
{
    char   path[320];
    UBYTE *bytes = NULL;
    BPTR   fh;
    LONG   size;

    *place = NULL;
    strlcpy(path, directory, sizeof(path));
    if (!AddPart(path, name, sizeof(path)))
        return FALSE;
    if (!(fh = Open(path, MODE_OLDFILE)))
        return IoErr() == ERROR_OBJECT_NOT_FOUND;
    if (Seek(fh, 0, OFFSET_END) >= 0 && (size = Seek(fh, 0, OFFSET_BEGINNING)) > 0 && (bytes = malloc(size)))
    {
        *length = size;
        if (Read(fh, bytes, size) != size)
        {
            free(bytes);
            bytes = NULL;
        }
    }
    Close(fh);
    *place = bytes;
    return bytes != NULL;
}

static struct FontSet *LoadSet(const char *directory)
{
    struct Operation op;
    struct FontSet  *set = calloc(1, sizeof(*set));
    amdt_status      status = AMDT_INVALID_ARGUMENT;
    ULONG            f, i;
    BOOL             loaded = TRUE;

    if (!set)
        return NULL;
    memset(&op, 0, sizeof(op));
    op.run = CreateFonts;
    op.set = set;
    strlcpy(set->directory, directory, sizeof(set->directory));
    for (f = 0; f < sizeof(family) / sizeof(family[0]) && loaded && !op.bytes[REGULAR]; f++)
    {
        loaded = LoadFile(directory, family[f][REGULAR], &op.bytes[REGULAR], &op.length[REGULAR]);
        for (i = REGULAR + 1; i < FACES && loaded && op.bytes[REGULAR]; i++)
            loaded = LoadFile(directory, family[f][i], &op.bytes[i], &op.length[i]);
    }
    if (loaded && op.bytes[REGULAR])
        status = Run(&op);
    for (i = 0; i < FACES; i++)
        free(op.bytes[i]);
    if (status != AMDT_OK)
    {
        FreeSet(set);
        return NULL;
    }
    return set;
}

static struct FontSet *AcquireFonts(void)
{
    struct FontSet *set = NULL, *unused = NULL;
    char            directory[256];

    if (GetVar(FONTS_VAR, directory, sizeof(directory), 0) <= 0)
        strlcpy(directory, DEFAULT_FONTS, sizeof(directory));
    if (!strcmp(directory, "none"))
        return NULL;

    ObtainSemaphore(&font_lock);
    if (current && (current->spoiled || strcmp(current->directory, directory)))
    {
        if (!current->users)
            unused = current;
        current = NULL; /* its last user frees it */
    }
    if (!current)
        current = LoadSet(directory);
    if ((set = current))
        set->users++;
    ReleaseSemaphore(&font_lock);
    FreeSet(unused);
    return set;
}

static void ReleaseFonts(struct FontSet *set)
{
    ObtainSemaphore(&font_lock);
    if (--set->users || set == current)
        set = NULL;
    ReleaseSemaphore(&font_lock);
    FreeSet(set);
}

/* ---- the view ---- */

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

static amdt_status DoLayout(struct Operation *op)
{
    struct MarkdownView *view = op->view;
    amdt_status          status;

    if (view->viewer)
    {
        MoveTo(view, op->top, op->left);
        status = amdt_viewer_resize(view->viewer, op->width, op->height);
    }
    else
    {
        amdt_bidi_page_options options;

        amdt_bidi_page_options_init(&options);
        options.cancel         = Pause;
        options.cancel_context = view;
        status = amdt_viewer_create_bidi(view->doc, &view->set->fonts, op->width, op->height, &options, &view->viewer);
        if (status == AMDT_OK)
            MoveTo(view, op->top, op->left);
    }
    if (status == AMDT_OK)
    {
        view->width  = op->width;
        view->height = op->height;
        Publish(view);
    }
    return status;
}

amdt_status ViewLayout(struct MarkdownView **place, const amdt_document *doc, struct Screen *screen,
                       LONG top, LONG left, ULONG width, ULONG height, BOOL cancellable)
{
    struct MarkdownView *view = *place;
    struct Operation     op;
    amdt_status          status;

    if (!screen || !width || !height || width > VIEW_LIMIT || height > VIEW_LIMIT ||
        !GetCyberMapAttr(screen->RastPort.BitMap, CYBRMATTR_ISCYBERGFX) ||
        GetCyberMapAttr(screen->RastPort.BitMap, CYBRMATTR_DEPTH) < MIN_DEPTH)
        return AMDT_LIMIT;

    if (view && view->set->spoiled)
    {
        ViewFree(view);
        *place = view = NULL;
    }
    if (!view)
    {
        struct FontSet *set = AcquireFonts();

        if (!set)
            return AMDT_INVALID_ARGUMENT;
        if (!(view = calloc(1, sizeof(*view))))
        {
            ReleaseFonts(set);
            return AMDT_OUT_OF_MEMORY;
        }
        view->set = set;
        view->doc = doc;
    }

    memset(&op, 0, sizeof(op));
    op.run    = DoLayout;
    op.view   = view;
    op.top    = top;
    op.left   = left;
    op.width  = width;
    op.height = height;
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
    ObtainSemaphore(&render_lock);
    amdt_viewer_free(view->viewer);
    ReleaseSemaphore(&render_lock);
    ReleaseFonts(view->set);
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

static amdt_status DoDraw(struct Operation *op)
{
    MoveTo(op->view, op->top, op->left);
    return amdt_viewer_render(op->view->viewer, 1, &op->bitmap);
}

amdt_status ViewDraw(struct MarkdownView *view, struct RastPort *rp, LONG x, LONG y, LONG top, LONG left)
{
    struct Operation op;
    amdt_status      status;

    memset(&op, 0, sizeof(op));
    op.run  = DoDraw;
    op.view = view;
    op.top  = top;
    op.left = left;
    status  = Run(&op);
    if (status == AMDT_OK)
    {
        size_t      stride;
        const void *pixels = amdt_cairo_bitmap_data(op.bitmap, &stride);

        WritePixelArray((APTR)pixels, 0, 0, stride, rp, x, y, view->width, view->height, CAIRO_PIXELS);
    }
    ObtainSemaphore(&render_lock);
    amdt_cairo_bitmap_free(op.bitmap);
    ReleaseSemaphore(&render_lock);
    return status;
}

static amdt_status TakeSelection(struct MarkdownView *view, char **text, ULONG *length)
{
    size_t      size;
    amdt_status status;

    *text = NULL;
    if (!amdt_viewer_selection(view->viewer))
        return AMDT_OK;
    status = amdt_viewer_copy_selection(view->viewer, NULL, 0, &size);
    if (status != AMDT_OK)
        return status;
    if (!(*text = malloc(size + 1)))
        return AMDT_OUT_OF_MEMORY;
    *length = size;
    return amdt_viewer_copy_selection(view->viewer, *text, size + 1, &size);
}

/* Links inside the document are followed by the viewer itself. */
static amdt_status Opened(struct MarkdownView *view, const amdt_viewer_event *event, struct ViewResult *result)
{
    size_t      size;
    amdt_status status;

    if (event->action.kind != AMDT_ACTION_COPY_CODE)
        return AMDT_OK;
    status = amdt_action_copy_code(view->doc, event->action, NULL, 0, &size);
    if (status != AMDT_OK)
        return status;
    if (!(result->text = malloc(size + 1)))
        return AMDT_OUT_OF_MEMORY;
    result->length = size;
    return amdt_action_copy_code(view->doc, event->action, result->text, size + 1, &size);
}

static amdt_status DoHandle(struct Operation *op)
{
    struct MarkdownView  *view   = op->view;
    amdt_viewer          *viewer = view->viewer;
    struct ViewResult    *result = op->result;
    const amdt_selection *s;
    amdt_selection        before;
    amdt_viewer_state     was, is;
    amdt_viewer_event     event;
    amdt_status           status = AMDT_OK;
    BOOL                  had;

    s = amdt_viewer_selection(viewer);
    if ((had = s != NULL))
        before = *s;
    amdt_viewer_state_get(viewer, &was);

    switch (op->input)
    {
    case VIEW_DOWN:
        status = amdt_viewer_down(viewer, op->x, op->y);
        break;
    case VIEW_WORD:
        status = amdt_viewer_bidi_select_word(viewer, op->x, op->y);
        break;
    case VIEW_MOVE:
        status = amdt_viewer_move(viewer, op->x, op->y);
        break;
    case VIEW_TICK:
        status = amdt_viewer_drag_scroll(viewer, op->x, op->y);
        break;
    case VIEW_UP:
        status = amdt_viewer_up(viewer, op->x, op->y, &event);
        if (status == AMDT_OK)
            status = Opened(view, &event, result);
        break;
    case VIEW_CANCEL:
        amdt_viewer_cancel(viewer);
        break;
    case VIEW_CLEAR:
        status = amdt_viewer_selection_set(viewer, NULL);
        break;
    case VIEW_NEXT:
    case VIEW_PREVIOUS:
        status = amdt_viewer_bidi_focus_step(viewer, op->input == VIEW_NEXT ? 1 : -1);
        break;
    case VIEW_OPEN:
        if (amdt_viewer_bidi_focus(viewer))
        {
            status = amdt_viewer_activate(viewer, amdt_viewer_bidi_focus(viewer), &event);
            if (status == AMDT_OK)
                status = Opened(view, &event, result);
        }
        break;
    case VIEW_BACK:
        if (!amdt_viewer_back(viewer))
        {
            ULONG page = was.height > 2 * VIEW_VERT_UNIT ? was.height - VIEW_VERT_UNIT : VIEW_VERT_UNIT;

            status = amdt_viewer_scroll(viewer, was.scroll_x, was.scroll_y > page ? was.scroll_y - page : 0);
        }
        break;
    case VIEW_STEP:
    case VIEW_LINE:
        status = op->input == VIEW_STEP ? amdt_viewer_bidi_step(viewer, op->x, 1) : amdt_viewer_bidi_vertical(viewer, op->x, 1);
        if (status == AMDT_INVALID_ARGUMENT)
            status = AMDT_OK; /* a document without text */
        break;
    case VIEW_ALL:
        status = amdt_viewer_bidi_select_all(viewer);
        if (status == AMDT_INVALID_ARGUMENT)
            status = AMDT_OK;
        break;
    }

    amdt_viewer_state_get(viewer, &is);
    s = amdt_viewer_selection(viewer);
    if (is.scroll_x != was.scroll_x || is.scroll_y != was.scroll_y)
    {
        Publish(view);
        result->scrolled = result->redraw = TRUE;
    }
    if (had != (s != NULL) || (s && memcmp(&before, s, sizeof(before))) || op->input == VIEW_UP ||
        op->input == VIEW_DOWN || op->input >= VIEW_NEXT) /* the caret and the focus are not compared */
        result->redraw = TRUE;
    return status;
}

amdt_status ViewHandle(struct MarkdownView *view, enum ViewInput input, LONG x, LONG y, struct ViewResult *result)
{
    struct Operation op;

    memset(result, 0, sizeof(*result));
    memset(&op, 0, sizeof(op));
    op.run    = DoHandle;
    op.view   = view;
    op.input  = input;
    op.x      = x;
    op.y      = y;
    op.result = result;
    return Run(&op);
}

static amdt_status DoSelection(struct Operation *op)
{
    return TakeSelection(op->view, &op->result->text, &op->result->length);
}

amdt_status ViewSelection(struct MarkdownView *view, char **text, ULONG *length)
{
    struct Operation  op;
    struct ViewResult result;
    amdt_status       status;

    memset(&result, 0, sizeof(result));
    memset(&op, 0, sizeof(op));
    op.run    = DoSelection;
    op.view   = view;
    op.result = &result;
    status    = Run(&op);
    if (status != AMDT_OK)
    {
        free(result.text);
        result.text = NULL;
    }
    *text   = result.text;
    *length = result.length;
    return status;
}

/* ---- the module ---- */

static int ViewInit(struct Library *base)
{
    InitSemaphore(&font_lock);
    InitSemaphore(&render_lock);
    return TRUE;
}

/* No object is left. Cairo keeps released fonts until told otherwise. */
static int ViewExpunge(struct Library *base)
{
    FreeSet(current);
    current = NULL;
    cairo_debug_reset_static_data();
    RunDestructors(); /* HarfBuzz; Pixman has a destructor of the module */
    return TRUE;
}

ADD2INITLIB(ViewInit, 0)
ADD2EXPUNGELIB(ViewExpunge, 0)
