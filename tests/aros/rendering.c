/* The Cairo renderer inside AROS: pictures through a window's RastPort, and
 * several processes sharing the renderer, as DataType objects do.
 *
 *   rendering rastport FILE FONTDIR SHOT
 *   rendering tasks FILE FONTDIR PROCESSES ROUNDS [UNLOCKED]
 *
 * Linked with native/memory.c, the allocator of the class: memory belongs to
 * no process. Renderer calls are serialized with one semaphore. UNLOCKED
 * leaves it out, to observe what the ports do without it. */
#include "../../tools/host_fonts.h"

#include <cairo.h>
#include <cybergraphx/cybergraphics.h>
#include <dos/dostags.h>
#include <exec/memory.h>
#include <graphics/rpattr.h>
#include <intuition/intuition.h>
#include <proto/cybergraphics.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/layers.h>

#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); return 20; } } while (0)
#define MAX_PROCESSES 16

/* Cairo's words are in the byte order of the machine. */
#if AROS_BIG_ENDIAN
#define CAIRO_PIXELS RECTFMT_ARGB32
#else
#define CAIRO_PIXELS RECTFMT_BGRA32
#endif

struct Library *CyberGfxBase;

static unsigned char *md;
static size_t         md_length;
static host_fonts     shared_fonts;

static ULONG Differences(const UBYTE *a, ULONG amod, const UBYTE *b, ULONG bmod, ULONG w, ULONG h)
{
    ULONG x, y, n = 0;

    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++)
            if ((((const ULONG *)(a + y * amod))[x] ^ ((const ULONG *)(b + y * bmod))[x]) & 0xffffff)
                n++;
    return n;
}

static int RastPort_(const char *shot)
{
    amdt_options       o;
    amdt_document     *doc;
    amdt_cairo_page   *page;
    amdt_cairo_bitmap *bitmap;
    struct Window     *win;
    struct RastPort   *rp;
    const UBYTE       *data;
    UBYTE             *back;
    size_t             stride;
    ULONG              w = 501, h = 400, x, y, depth, checks = 0; /* odd width */
    static const UWORD part[][4] = { {0,0,501,400}, {1,0,499,400}, {3,5,17,9}, {250,199,1,1}, {500,0,1,400}, {7,399,490,1} };

    amdt_options_init(&o);
    o.gfm = 1;
    CHECK(amdt_parse(md, md_length, &o, &doc) == AMDT_OK);
    CHECK(amdt_cairo_page_build(doc, &shared_fonts.fonts, w, &page) == AMDT_OK);
    CHECK(amdt_cairo_render(page, w, h, 0, 100, &bitmap) == AMDT_OK);
    data = amdt_cairo_bitmap_data(bitmap, &stride);
    win = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 20, WA_InnerWidth, w + 10, WA_InnerHeight, h + 10,
        WA_Title, (IPTR)"cairo", WA_DragBar, TRUE, WA_Activate, TRUE, WA_SimpleRefresh, TRUE, TAG_DONE);
    CHECK(win);
    rp = win->RPort;
    depth = GetCyberMapAttr(rp->BitMap, CYBRMATTR_DEPTH);
    back = AllocVec(w * h * 4, MEMF_ANY);
    CHECK(back);
    for (x = 0; x < sizeof(part) / sizeof(part[0]); x++)
    {
        const UWORD *p = part[x];
        ULONG        left = win->BorderLeft + 3, top = win->BorderTop + 2;

        SetRPAttrs(rp, RPTAG_PenMode, FALSE, RPTAG_FgColor, 0x123456, TAG_DONE);
        RectFill(rp, win->BorderLeft, win->BorderTop, win->BorderLeft + w + 9, win->BorderTop + h + 9);
        WritePixelArray((APTR)data, p[0], p[1], stride, rp, left, top, p[2], p[3], CAIRO_PIXELS);
        ReadPixelArray(back, 0, 0, p[2] * 4, rp, left, top, p[2], p[3], CAIRO_PIXELS);
        CHECK(Differences(data + p[1] * stride + p[0] * 4, stride, back, p[2] * 4, p[2], p[3]) == 0);
        /* nothing beside it was touched */
        CHECK((ReadRGBPixel(rp, left - 1, top) & 0xffffff) == 0x123456);
        CHECK((ReadRGBPixel(rp, left + p[2], top + p[3] - 1) & 0xffffff) == 0x123456);
        CHECK((ReadRGBPixel(rp, left, top + p[3]) & 0xffffff) == 0x123456);
        checks++;
    }
    printf("rastport: %lu rectangles read back identical\n", (unsigned long)checks);

    /* A clip region, as a DataType has inside its client's window. */
    {
        struct Region    *region = NewRegion(), *old;
        struct Rectangle  r = { win->BorderLeft + 50, win->BorderTop + 60, win->BorderLeft + 149, win->BorderTop + 99 };

        CHECK(region && OrRectRegion(region, &r));
        SetRPAttrs(rp, RPTAG_FgColor, 0x654321, TAG_DONE);
        RectFill(rp, win->BorderLeft, win->BorderTop, win->BorderLeft + w + 9, win->BorderTop + h + 9);
        LockLayer(0, win->WLayer);
        old = InstallClipRegion(win->WLayer, region);
        WritePixelArray((APTR)data, 0, 0, stride, rp, win->BorderLeft, win->BorderTop, w, h, CAIRO_PIXELS);
        InstallClipRegion(win->WLayer, old);
        UnlockLayer(win->WLayer);
        DisposeRegion(region);
        ReadPixelArray(back, 0, 0, w * 4, rp, win->BorderLeft, win->BorderTop, w, h, CAIRO_PIXELS);
        for (y = 0; y < h; y++)
            for (x = 0; x < w; x++)
            {
                ULONG got = ((ULONG *)(back + y * w * 4))[x] & 0xffffff;
                BOOL  in = x >= 50 && x < 150 && y >= 60 && y < 100;

                CHECK(got == (in ? ((const ULONG *)(data + y * stride))[x] & 0xffffff : 0x654321));
            }
        puts("rastport: clip region respected");
    }

    /* Transparency: what WritePixelArrayAlpha expects of a 50% black pixel.
     * Cairo stores premultiplied colour; the window is white. */
    {
        ULONG words[2] = { 0x80800000, 0x80ff0000 }, c[2]; /* 50% red: premultiplied, straight */

        SetRPAttrs(rp, RPTAG_FgColor, 0xffffff, TAG_DONE);
        RectFill(rp, win->BorderLeft, win->BorderTop, win->BorderLeft + 9, win->BorderTop + 9);
#if !AROS_BIG_ENDIAN
        words[0] = AROS_SWAP_BYTES_LONG(words[0]); /* ARGB bytes */
        words[1] = AROS_SWAP_BYTES_LONG(words[1]);
#endif
        WritePixelArrayAlpha(words, 0, 0, 8, rp, win->BorderLeft, win->BorderTop, 2, 1, 0xffffffff);
        c[0] = ReadRGBPixel(rp, win->BorderLeft, win->BorderTop) & 0xffffff;
        c[1] = ReadRGBPixel(rp, win->BorderLeft + 1, win->BorderTop) & 0xffffff;
        printf("alpha: 50%% red on white: premultiplied gives %06lx, straight gives %06lx (right: ff7f7f)\n",
            (unsigned long)c[0], (unsigned long)c[1]);
    }
    WritePixelArray((APTR)data, 0, 0, stride, rp, win->BorderLeft, win->BorderTop, w, h, CAIRO_PIXELS);
    CHECK(amdt_cairo_bitmap_png(bitmap, shot) == AMDT_OK);
    printf("rastport: depth %lu passed\n", (unsigned long)depth);
    Delay(10);
    FreeVec(back);
    CloseWindow(win);
    amdt_cairo_bitmap_free(bitmap);
    amdt_cairo_page_free(page);
    amdt_free(doc);
    return 0;
}

struct Worker
{
    ULONG width, want, rounds, good, bad, errors, stack;
};

static struct Worker          worker[MAX_PROCESSES];
static struct SignalSemaphore lock;
static BOOL                   unlocked;
static struct Task           *parent;
static BYTE                   parent_signal;
static volatile ULONG         next_worker, done_workers;

static void Take(void)    { if (!unlocked) ObtainSemaphore(&lock); }
static void Release_(void) { if (!unlocked) ReleaseSemaphore(&lock); }

static ULONG Picture(const amdt_cairo_bitmap *b)
{
    size_t       stride;
    const UBYTE *data = amdt_cairo_bitmap_data(b, &stride);
    ULONG        x, y, h = 2166136261u;

    for (y = 0; y < amdt_cairo_bitmap_height(b); y++)
        for (x = 0; x < amdt_cairo_bitmap_width(b); x++)
            h = (h ^ ((const ULONG *)(data + y * stride))[x]) * 16777619u;
    return h;
}

/* One object's life. Own document and page; the fonts are shared or own. */
static amdt_status Life(ULONG width, BOOL own_font, ULONG *hash)
{
    amdt_options       o;
    amdt_document     *doc = NULL;
    amdt_cairo_page   *page = NULL;
    amdt_cairo_bitmap *bitmap = NULL;
    amdt_cairo_fonts   fonts = shared_fonts.fonts;
    amdt_cairo_font   *own = NULL;
    amdt_status        s;

    amdt_options_init(&o);
    o.gfm = 1;
    s = amdt_parse(md, md_length, &o, &doc);
    if (s == AMDT_OK && own_font)
    {
        extern unsigned char *font_bytes;
        extern size_t         font_length;

        Take();
        s = amdt_cairo_font_create(font_bytes, font_length, 0, 16, &own);
        Release_();
        fonts.regular = own;
    }
    if (s == AMDT_OK)
    {
        Take();
        s = amdt_cairo_page_build(doc, &fonts, width, &page);
        Release_();
    }
    if (s == AMDT_OK)
    {
        Take();
        s = amdt_cairo_render(page, width, 400, 0, 0, &bitmap);
        Release_();
    }
    if (s == AMDT_OK)
        *hash = Picture(bitmap);
    Take();
    amdt_cairo_bitmap_free(bitmap);
    amdt_cairo_page_free(page);
    amdt_cairo_font_free(own);
    Release_();
    amdt_free(doc);
    return s;
}

unsigned char *font_bytes;
size_t         font_length;

#define STACK (512 * 1024)
#define FILL  0xA5

static void Worker(void)
{
    struct Task   *me = FindTask(NULL);
    struct Worker *w;
    UBYTE         *p, *low = me->tc_SPLower, *here = (UBYTE *)&p - 4096;
    ULONG          i, hash;

    for (p = low; p < here; p++)
        *p = FILL;
    Forbid();
    w = &worker[next_worker++];
    Permit();
    for (i = 0; i < w->rounds; i++)
    {
        hash = 0;
        if (Life(w->width, i & 1, &hash) != AMDT_OK)
            w->errors++;
        else if (hash == w->want)
            w->good++;
        else
            w->bad++;
    }
    for (p = low; *p == FILL; p++)
        ;
    w->stack = (UBYTE *)me->tc_SPUpper - p;
    Forbid(); /* until this process is gone */
    done_workers++;
    Signal(parent, 1UL << parent_signal);
}

static int Tasks(ULONG count, ULONG rounds)
{
    ULONG i, good = 0, bad = 0, errors = 0, stack = 0, before, after;
    int   pass;

    CHECK(count && count <= MAX_PROCESSES);
    InitSemaphore(&lock);
    parent = FindTask(NULL);
    parent_signal = AllocSignal(-1);
    CHECK(parent_signal != -1);
    for (i = 0; i < count; i++)
    {
        worker[i].width = 300 + i * 37;
        worker[i].rounds = rounds;
        CHECK(Life(worker[i].width, FALSE, &worker[i].want) == AMDT_OK);
    }
    before = 0;
    for (pass = 0; pass < 3; pass++) /* new processes each time */
    {
        next_worker = done_workers = 0;
        for (i = 0; i < count; i++)
            CHECK(CreateNewProcTags(NP_Entry, (IPTR)Worker, NP_Name, (IPTR)"render worker",
                NP_StackSize, STACK, NP_Priority, i & 1 ? 0 : -1, TAG_DONE));
        while (done_workers < count)
            Wait(1UL << parent_signal);
        Delay(25);
        after = AvailMem(MEMF_ANY);
        if (pass == 0)
            before = after;
    }
    for (i = 0; i < count; i++)
    {
        good += worker[i].good;
        bad += worker[i].bad;
        errors += worker[i].errors;
        if (worker[i].stack > stack)
            stack = worker[i].stack;
    }
    printf("tasks: %lu processes in 3 passes, %s: %lu pictures equal to the serial one, %lu different, %lu errors\n",
        (unsigned long)count, unlocked ? "UNLOCKED" : "serialized", (unsigned long)good, (unsigned long)bad,
        (unsigned long)errors);
    printf("memory: largest worker stack %lu; free memory between pass 1 and 3 changed by %ld\n",
        (unsigned long)stack, (long)before - (long)after);
    FreeSignal(parent_signal);
    return bad || errors || good != count * rounds * 3 ? 20 : 0;
}

int main(int argc, char **argv)
{
    int  rc = 20;
    char path[512];

    if (argc < 5 || read_bytes(argv[2], 4u << 20, &md, &md_length) != AMDT_OK)
        return 20;
    if (host_fonts_load(argv[3], &shared_fonts) != AMDT_OK)
        return 20;
    snprintf(path, sizeof(path), "%s/DejaVuSans.ttf", argv[3]);
    if (read_bytes(path, 4u << 20, &font_bytes, &font_length) != AMDT_OK)
        return 20;
    CyberGfxBase = OpenLibrary("cybergraphics.library", 0);
    if (!CyberGfxBase)
        return 20;
    if (!strcmp(argv[1], "rastport"))
        rc = RastPort_(argv[4]);
    else if (!strcmp(argv[1], "tasks") && argc >= 6)
    {
        unlocked = argc > 6;
        rc = Tasks(atoi(argv[4]), atoi(argv[5]));
    }
    CloseLibrary(CyberGfxBase);
    host_fonts_free(&shared_fonts);
    /* As the class must when it is expunged: the memory of Cairo's caches
     * belongs to no process and would stay. */
    if (!unlocked)
        cairo_debug_reset_static_data();
    free(font_bytes);
    free(md);
    puts(rc ? "rendering FAILED" : "rendering passed");
    return rc;
}
