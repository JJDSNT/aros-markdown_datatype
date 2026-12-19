/* AROS guest test for markdown.datatype in a real window.
 *   dtview view FILE NAME [FONT SIZE]  open, resize, scroll, copy, save, dispose
 *   dtview mouse FILE SHORT NOROWS     select with the mouse
 *   dtview print FILE NAME   print, also while the object is resized
 *   dtview clip FILE         open FILE's text from the clipboard
 *   dtview faults FILE       fail each allocation of the class in turn
 *   dtview stress FILE N     open and dispose N times while layout runs
 *   dtview shot NAME         ask the host for a screenshot
 *   dtview window TEXT       wait for a window whose title contains TEXT
 * Results go to SYS:out/. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/utility.h>
#include <proto/datatypes.h>
#include <proto/iffparse.h>
#include <exec/memory.h>
#include <dos/dostags.h>
#include <exec/errors.h>
#include <exec/io.h>
#include <aros/libcall.h>
#include <devices/printer.h>
#include <devices/prtbase.h>
#include <intuition/icclass.h>
#include <intuition/intuitionbase.h>
#include <intuition/gadgetclass.h>
#include <datatypes/datatypes.h>
#include <datatypes/datatypesclass.h>
#include <datatypes/textclass.h>
#include <libraries/iffparse.h>

#include "memory_faults.h"

struct Library *DataTypesBase;

static struct DTSpecialInfo *info(Object *o)
{ return (struct DTSpecialInfo *)((struct Gadget *)o)->SpecialInfo; }

static IPTR get(Object *o, ULONG tag)
{
    IPTR v = 0;
    GetDTAttrs(o, tag, (IPTR)&v, TAG_DONE);
    return v;
}

static int messages(struct Window *w, Object *o)
{
    struct IntuiMessage *m;
    int count = 0;
    while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
        if (m->Class == IDCMP_IDCMPUPDATE && FindTagItem(DTA_Sync, (struct TagItem *)m->IAddress))
            RefreshDTObjects(o, w, NULL, TAG_DONE);
        ReplyMsg((struct Message *)m);
        ++count;
    }
    return count;
}

/* Until no layout runs and no message came for ten ticks; 20 s at most. */
static int settle(struct Window *w, Object *o)
{
    int quiet = 0, i;
    for (i = 0; i < 1000; ++i) {
        if (messages(w, o) || (info(o)->si_Flags & (DTSIF_LAYOUT | DTSIF_LAYOUTPROC))) quiet = 0;
        else if (++quiet == 10) return 1;
        Delay(1);
    }
    return 0;
}

/* Intuition resizes later, and may merge requests that come close together. */
static void resize(struct Window *w, int width)
{ ChangeWindowBox(w, w->LeftEdge, w->TopEdge, width, w->Height); }

static int resized(struct Window *w, Object *o, int width)
{
    int i;
    for (i = 0; i < 500 && w->Width != width; ++i) { messages(w, o); Delay(1); }
    return w->Width == width && settle(w, o);
}

/* Ask the host for a screenshot, or to run xdotool with these arguments. */
static int host(const char *name, const char *input)
{
    char path[128], request[128];
    int i;
    FILE *f;
    BPTR lock;
    snprintf(path, sizeof(path), "SYS:out/%s.tmp", name);
    snprintf(request, sizeof(request), "SYS:out/%s.req", name);
    if (!(f = fopen(path, "w"))) return 0;
    fputs(input, f);
    fclose(f);
    if (!Rename(path, request)) return 0; /* complete when it appears */
    snprintf(path, sizeof(path), "SYS:out/%s.ok", name);
    for (i = 0; i < 1000; ++i) {
        if ((lock = Lock(path, SHARED_LOCK))) { UnLock(lock); return 1; }
        Delay(1);
    }
    return 0;
}

static int shot(const char *name) { return host(name, ""); }

static int dump(Object *o, const char *name, const char *part, FILE *log)
{
    char path[128];
    struct List *list = (struct List *)get(o, TDTA_LineList);
    struct TextFont *font = (struct TextFont *)get(o, DTA_TextFont);
    struct IBox *domain = (struct IBox *)get(o, DTA_Domain);
    struct Line *line;
    ULONG rows = 0;
    FILE *f;
    snprintf(path, sizeof(path), "SYS:out/%s-%s.txt", name, part);
    if (!(f = fopen(path, "w"))) return 0;
    ObtainSemaphoreShared(&info(o)->si_Lock);
    ForeachNode(list, line) {
        int style = ((line->ln_Style & FSF_BOLD) ? 1 : 0) | ((line->ln_Style & FSF_ITALIC) ? 2 : 0) |
                    ((line->ln_Style & FSF_UNDERLINED) ? 4 : 0) | (line->ln_FgPen == 3 ? 8 : 0);
        fprintf(f, "%lu\t%d\t%d\t%d\t", (unsigned long)rows, (int)line->ln_XOffset, (int)line->ln_Width, style);
        fwrite(line->ln_Text, 1, line->ln_TextLen, f);
        fputc('\n', f);
        if (line->ln_Flags & LNF_LF) ++rows;
    }
    ReleaseSemaphore(&info(o)->si_Lock);
    fclose(f);
    fprintf(log, "%s width=%d digit=%d proportional=%d rows=%lu total=%ld visible=%ld top=%ld "
            "unit=%ld htotal=%ld hvisible=%ld htop=%ld\n", part,
            (int)domain->Width, (int)font->tf_XSize, !!(font->tf_Flags & FPF_PROPORTIONAL), (unsigned long)rows,
            (long)get(o, DTA_TotalVert), (long)get(o, DTA_VisibleVert), (long)get(o, DTA_TopVert),
            (long)info(o)->si_HorizUnit, (long)get(o, DTA_TotalHoriz), (long)get(o, DTA_VisibleHoriz),
            (long)get(o, DTA_TopHoriz));
    return 1;
}

/* Advances of the object's font, for the host to repeat the layout. */
static int dump_font(Object *o, const char *name)
{
    char path[128];
    struct RastPort rp;
    FILE *f;
    int i;
    snprintf(path, sizeof(path), "SYS:out/%s.font", name);
    if (!(f = fopen(path, "w"))) return 0;
    InitRastPort(&rp);
    SetFont(&rp, (struct TextFont *)get(o, DTA_TextFont));
    for (i = 0; i < 256; ++i) { UBYTE c = i; fprintf(f, "%d\n", (int)TextLength(&rp, &c, 1)); }
    fclose(f);
    return 1;
}

static struct Window *window(void)
{
    return OpenWindowTags(NULL, WA_Title, (IPTR)"dtview", WA_Left, 10, WA_Top, 20,
        WA_InnerWidth, 560, WA_InnerHeight, 380, WA_MinWidth, 80, WA_MinHeight, 60,
        WA_MaxWidth, ~0, WA_MaxHeight, ~0, WA_SizeGadget, TRUE, WA_DragBar, TRUE,
        WA_DepthGadget, TRUE, WA_Activate, TRUE, WA_SimpleRefresh, TRUE,
        WA_IDCMP, IDCMP_IDCMPUPDATE | IDCMP_NEWSIZE | IDCMP_REFRESHWINDOW, TAG_DONE);
}

static struct TextAttr *wanted_font; /* NULL = the class default */

static Object *show(struct Window *w, const char *file)
{
    Object *o = NewDTObject((APTR)file, ICA_TARGET, ICTARGET_IDCMP, GA_ID, 1,
        wanted_font ? DTA_TextAttr : TAG_IGNORE, (IPTR)wanted_font, TAG_DONE);
    if (!o) return NULL;
    SetDTAttrs(o, NULL, NULL, GA_Left, w->BorderLeft, GA_Top, w->BorderTop,
        GA_RelWidth, -(w->BorderLeft + w->BorderRight), GA_RelHeight, -(w->BorderTop + w->BorderBottom),
        TAG_DONE);
    AddDTObject(w, NULL, o, -1);
    RefreshDTObjects(o, w, NULL, TAG_DONE);
    return o;
}

static int view(const char *file, const char *name)
{
    static const WORD step[] = { -300, -100, -200, -50, -250 };
    char path[128];
    struct Window *w = window();
    Object *o;
    FILE *log;
    BPTR fh;
    int i, ok, full;
    snprintf(path, sizeof(path), "SYS:out/%s.log", name);
    if (!w || !(log = fopen(path, "w"))) return 20;
    if (!(o = show(w, file))) { fprintf(log, "open failed\n"); fclose(log); CloseWindow(w); return 20; }
    full = w->Width;
    ok = settle(w, o) && dump_font(o, name) && dump(o, name, "wide", log);
    snprintf(path, sizeof(path), "%s-wide", name);
    ok = shot(path) && ok;

    SetDTAttrs(o, w, NULL, DTA_TopVert, 5, TAG_DONE);
    ok = settle(w, o) && dump(o, name, "scrolled", log) && ok;
    snprintf(path, sizeof(path), "%s-scrolled", name);
    ok = shot(path) && ok;

    if (get(o, DTA_TotalHoriz) > get(o, DTA_VisibleHoriz)) {
        SetDTAttrs(o, w, NULL, DTA_TopHoriz, get(o, DTA_TotalHoriz) - get(o, DTA_VisibleHoriz), TAG_DONE);
        ok = settle(w, o) && dump(o, name, "right", log) && ok;
        snprintf(path, sizeof(path), "%s-right", name);
        ok = shot(path) && ok;
        SetDTAttrs(o, w, NULL, DTA_TopHoriz, 0, TAG_DONE);
    }

    for (i = 0; i < 5; ++i) { /* each may interrupt the previous layout */
        resize(w, full + step[i]);
        Delay(3);
        messages(w, o);
    }
    ok = resized(w, o, full + step[4]) && dump(o, name, "narrow", log) && ok;
    SetDTAttrs(o, w, NULL, DTA_TopVert, get(o, DTA_TotalVert) - get(o, DTA_VisibleVert), TAG_DONE);
    ok = settle(w, o) && ok;
    snprintf(path, sizeof(path), "%s-narrow", name);
    ok = shot(path) && ok;
    /* Fewer rows at the old width: the position must move back into range. */
    resize(w, full);
    ok = resized(w, o, full) && dump(o, name, "again", log) && ok;

    snprintf(path, sizeof(path), "SYS:out/%s.raw", name);
    if ((fh = Open(path, MODE_NEWFILE))) {
        struct dtWrite msg;
        msg.MethodID = DTM_WRITE; msg.dtw_GInfo = NULL; msg.dtw_FileHandle = fh;
        msg.dtw_Mode = DTWM_RAW; msg.dtw_AttrList = NULL;
        DoDTMethodA(o, w, NULL, (Msg)&msg);
        Close(fh);
    }
    {
        struct dtGeneral msg;
        msg.MethodID = DTM_COPY; msg.dtg_GInfo = NULL;
        DoDTMethodA(o, w, NULL, (Msg)&msg);
    }
    RemoveDTObject(w, o);
    DisposeDTObject(o);
    CloseWindow(w);
    fprintf(log, "%s\n", ok ? "complete" : "incomplete");
    fclose(log);
    return ok ? 0 : 10;
}

static int stress(const char *file, int count)
{
    LONG before = 0, after;
    int i;
    for (i = 0; i < count + 2; ++i) {
        struct Window *w;
        Object *o;
        if (i == 2) before = AvailMem(MEMF_ANY); /* after two warm-up rounds */
        if (!(w = window())) return 20;
        if (!(o = show(w, file))) { CloseWindow(w); return 20; }
        if (i & 1) { resize(w, w->Width - 200); Delay(1); messages(w, o); }
        RemoveDTObject(w, o);
        DisposeDTObject(o);
        CloseWindow(w);
    }
    after = AvailMem(MEMF_ANY);
    printf("%s rounds=%d lost=%ld\n", file, count, (long)(before - after));
    return 0;
}

/* ---- clipboard ---- */

static int clip_put(const char *text, LONG length)
{
    struct IFFHandle *iff = AllocIFF();
    int ok = 0;
    if (!iff) return 0;
    if ((iff->iff_Stream = (IPTR)OpenClipboard(0))) {
        InitIFFasClip(iff);
        if (!OpenIFF(iff, IFFF_WRITE)) {
            ok = !PushChunk(iff, MAKE_ID('F','T','X','T'), ID_FORM, IFFSIZE_UNKNOWN) &&
                 !PushChunk(iff, 0, MAKE_ID('C','H','R','S'), IFFSIZE_UNKNOWN) &&
                 WriteChunkBytes(iff, (APTR)text, length) == length && !PopChunk(iff) && !PopChunk(iff);
            CloseIFF(iff);
        }
        CloseClipboard((struct ClipboardHandle *)iff->iff_Stream);
    }
    FreeIFF(iff);
    return ok;
}

/* Text of the first CHRS chunk. */
static LONG clip_get(char *text, LONG size)
{
    struct IFFHandle *iff = AllocIFF();
    LONG length = -1;
    if (!iff) return -1;
    if ((iff->iff_Stream = (IPTR)OpenClipboard(0))) {
        InitIFFasClip(iff);
        if (!OpenIFF(iff, IFFF_READ)) {
            if (!StopChunk(iff, MAKE_ID('F','T','X','T'), MAKE_ID('C','H','R','S')) && !ParseIFF(iff, IFFPARSE_SCAN))
                length = ReadChunkBytes(iff, text, size);
            CloseIFF(iff);
        }
        CloseClipboard((struct ClipboardHandle *)iff->iff_Stream);
    }
    FreeIFF(iff);
    return length;
}

static int clip(const char *file)
{
    static char text[4096];
    FILE *f = fopen(file, "rb");
    LONG n;
    Object *o;
    if (!f) return 20;
    n = fread(text, 1, sizeof(text), f);
    fclose(f);
    if (!clip_put(text, n)) return 20;
    o = NewDTObject(NULL, DTA_SourceType, DTST_CLIPBOARD, TAG_DONE);
    if (o) {
        struct DataType *dt = (struct DataType *)get(o, DTA_DataType);
        printf("ok %s %s\n", dt ? (char *)dt->dtn_Header->dth_Name : "-", dt ? (char *)dt->dtn_Header->dth_BaseName : "-");
        DisposeDTObject(o);
    } else printf("error %ld\n", (long)IoErr());
    return 0;
}

/* ---- mouse ---- */

/* Screen position just inside character `at` of the first run with text. */
static int place(struct Window *w, Object *o, const char *text, int *x, int *y)
{
    struct List *list = (struct List *)get(o, TDTA_LineList);
    struct TextFont *font = (struct TextFont *)get(o, DTA_TextFont);
    struct IBox *domain = (struct IBox *)get(o, DTA_Domain);
    struct Line *line;
    struct RastPort rp;
    int row = 0, length = strlen(text), i, found = 0;
    InitRastPort(&rp);
    SetFont(&rp, font);
    ObtainSemaphoreShared(&info(o)->si_Lock);
    ForeachNode(list, line) {
        for (i = 0; !found && i + length <= (int)line->ln_TextLen; ++i)
            if (!memcmp(line->ln_Text + i, text, length)) {
                *x = w->LeftEdge + domain->Left + line->ln_XOffset + TextLength(&rp, line->ln_Text, i) + 2;
                *y = w->TopEdge + domain->Top + (row - (int)get(o, DTA_TopVert)) * font->tf_YSize + font->tf_YSize / 2;
                found = 1;
            }
        if (found) break;
        if (line->ln_Flags & LNF_LF) ++row;
    }
    ReleaseSemaphore(&info(o)->si_Lock);
    return found;
}

static void mouse_result(FILE *log, struct Window *w, Object *o, const char *name, const char *input)
{
    static char text[4096];
    LONG n;
    int i, ok, quiet;
    clip_put("none", 4);
    ok = host(name, input);
    quiet = settle(w, o);
    n = clip_get(text, sizeof(text));
    fprintf(log, "%s\t%s\t", name, ok && quiet ? "ok" : "timeout");
    for (i = 0; i < n; ++i) fputs(text[i] == '\n' ? "\\n" : text[i] == '\t' ? "\\t" : (char[]){ text[i], 0 }, log);
    fputc('\n', log);
    fflush(log);
}

#define PAUSE "sleep 0.06 "
static void drag(FILE *log, struct Window *w, Object *o, const char *name, int x1, int y1, int x2, int y2)
{
    char input[256];
    snprintf(input, sizeof(input), "mousemove %d %d " PAUSE "mousedown 1 " PAUSE "mousemove %d %d " PAUSE
             "mousemove %d %d " PAUSE "mouseup 1 " PAUSE, x1, y1, (x1 + x2) / 2, (y1 + y2) / 2, x2, y2);
    mouse_result(log, w, o, name, input);
}

static int mouse(const char *file, const char *small, const char *norows)
{
    struct Window *w = window();
    Object *o;
    FILE *log = fopen("SYS:out/mouse.log", "w");
    char input[256];
    int x1, y1, x2, y2, full;
    if (!w || !log || !(o = show(w, file)) || !settle(w, o)) return 20;
    full = w->Width;
    ActivateWindow(w);
    if (!place(w, o, "documento", &x1, &y1) || !place(w, o, ", aberto", &x2, &y2)) return 20;
    drag(log, w, o, "drag-runs", x1, y1, x2, y2);
    Delay(60); /* not a double click */
    if (!place(w, o, "Markdown", &x1, &y1) || !place(w, o, "nativo", &x2, &y2)) return 20;
    drag(log, w, o, "drag-rows", x1, y1, x2, y2);
    Delay(60);
    drag(log, w, o, "drag-up", x2, y2, x1, y1);
    Delay(60);
    if (!place(w, o, "projeto", &x1, &y1)) return 20;
    snprintf(input, sizeof(input), "mousemove %d %d " PAUSE "mousedown 1 " PAUSE "mouseup 1 " PAUSE
             "mousedown 1 " PAUSE "mouseup 1 " PAUSE, x1 + 20, y1);
    mouse_result(log, w, o, "double-click", input);
    Delay(60);

    /* A new layout while the button is down: the old lines go away. */
    if (!place(w, o, "Markdown", &x1, &y1) || !place(w, o, "nativo", &x2, &y2)) return 20;
    snprintf(input, sizeof(input), "mousemove %d %d " PAUSE "mousedown 1 " PAUSE "mousemove %d %d " PAUSE, x1, y1, x2, y2);
    mouse_result(log, w, o, "held", input);
    resize(w, full - 200);
    fprintf(log, "held-resize\t%s\t\n", resized(w, o, full - 200) ? "ok" : "timeout");
    snprintf(input, sizeof(input), "mousemove %d %d " PAUSE "mousemove %d %d " PAUSE "mouseup 1 " PAUSE, x1 + 30, y1 + 60, x1 + 9, y1);
    mouse_result(log, w, o, "held-release", input);
    Delay(60);
    if (!place(w, o, "Markdown", &x1, &y1) || !place(w, o, "no AROS", &x2, &y2)) return 20;
    drag(log, w, o, "after-resize", x1, y1, x2, y2);
    RemoveDTObject(w, o); DisposeDTObject(o);

    /* Selections that begin in the empty area under the text. */
    Delay(60);
    if (!(o = show(w, small)) || !settle(w, o) || !place(w, o, "fim", &x1, &y1)) return 20;
    drag(log, w, o, "below-text", x1, y1 + 120, x1, y1);
    RemoveDTObject(w, o); DisposeDTObject(o);
    Delay(60);
    if (!(o = show(w, norows)) || !settle(w, o)) return 20;
    drag(log, w, o, "no-rows", x1, y1, x1 + 60, y1 + 60);
    RemoveDTObject(w, o); DisposeDTObject(o);
    CloseWindow(w);
    fputs("complete\n", log);
    fclose(log);
    return 0;
}

/* ---- printing ---- */

/* A device that only keeps what is written, so the output can be compared. */
static char printed[65536];
static ULONG printed_length, print_delay, print_calls;

AROS_LH1(void, FakeBeginIO, AROS_LHA(struct IORequest *, io, A1), struct Library *, base, 5, Fake)
{
    AROS_LIBFUNC_INIT
    struct IOStdReq *r = (struct IOStdReq *)io;
    (void)base;
    ++print_calls;
    if (print_delay) Delay(print_delay);
    r->io_Error = r->io_Command == CMD_WRITE ? 0 : IOERR_NOCMD;
    if (!r->io_Error && r->io_Length <= sizeof(printed) - printed_length) {
        memcpy(printed + printed_length, r->io_Data, r->io_Length);
        printed_length += r->io_Length;
    }
    r->io_Message.mn_Node.ln_Type = NT_MESSAGE;
    if (!(r->io_Flags & IOF_QUICK)) ReplyMsg(&r->io_Message);
    AROS_LIBFUNC_EXIT
}

AROS_LH1(LONG, FakeAbortIO, AROS_LHA(struct IORequest *, io, A1), struct Library *, base, 6, Fake)
{
    AROS_LIBFUNC_INIT
    (void)io; (void)base;
    return IOERR_NOCMD;
    AROS_LIBFUNC_EXIT
}

static int save_printed(const char *name, const char *part)
{
    char path[128];
    FILE *f;
    int ok;
    snprintf(path, sizeof(path), "SYS:out/%s-%s.prt", name, part);
    if (!(f = fopen(path, "w"))) return 0;
    ok = fwrite(printed, 1, printed_length, f) == printed_length;
    fclose(f);
    return ok;
}

/* Print on a process of its own. Not with PrintDTObjectA(): the one of this
 * AROS passes a wrong object to SetAttrs() and crashes. */
static struct { Object *object; struct Library *device; volatile int running; } job;

static void print_process(void)
{
    struct MsgPort *port = CreateMsgPort();
    union printerIO *io = port ? (union printerIO *)CreateIORequest(port, sizeof(*io)) : NULL;
    if (io) {
        struct dtPrint msg;
        io->ios.io_Device = (struct Device *)job.device;
        msg.MethodID = DTM_PRINT; msg.dtp_GInfo = NULL; msg.dtp_PIO = io; msg.dtp_AttrList = NULL;
        DoMethodA(job.object, (Msg)&msg);
        DeleteIORequest((struct IORequest *)io);
    }
    DeleteMsgPort(port);
    Forbid(); /* until the process is gone */
    job.running = 0;
}

static int print(const char *file, const char *name)
{
    APTR vectors[] = { NULL, NULL, NULL, NULL, AROS_SLIB_ENTRY(FakeBeginIO, Fake, 5),
                       AROS_SLIB_ENTRY(FakeAbortIO, Fake, 6), (APTR)-1 };
    struct Library *device = MakeLibrary(vectors, NULL, NULL, sizeof(struct Device), BNULL);
    struct MsgPort *port = CreateMsgPort();
    union printerIO *io = port ? (union printerIO *)CreateIORequest(port, sizeof(*io)) : NULL;
    struct Window *w = window();
    struct dtPrint msg;
    Object *o;
    FILE *log;
    char path[128];
    int ok, i, full, changes = 0;
    snprintf(path, sizeof(path), "SYS:out/%s.log", name);
    if (!device || !io || !w || !(log = fopen(path, "w")) || !(o = show(w, file))) return 20;
    full = w->Width;
    ok = settle(w, o) && dump_font(o, name) && dump(o, name, "wide", log);
    io->ios.io_Device = (struct Device *)device;
    msg.MethodID = DTM_PRINT; msg.dtp_GInfo = NULL; msg.dtp_PIO = io; msg.dtp_AttrList = NULL;
    DoDTMethodA(o, w, NULL, (Msg)&msg);
    ok = save_printed(name, "direct") && ok;

    /* On the print process, one tick per write, with layouts meanwhile. */
    printed_length = print_calls = 0; print_delay = 1;
    job.object = o; job.device = device; job.running = 1;
    if (!CreateNewProcTags(NP_Entry, (IPTR)print_process, NP_Name, (IPTR)"dtview print",
                           NP_StackSize, 65536, TAG_DONE)) return 20;
    for (i = 0; i < 1000 && print_calls < 5; ++i) Delay(1);
    for (i = 0; i < 4; ++i) {
        ULONG before = print_calls;
        resize(w, full - (i & 1 ? 0 : 200));
        ok = resized(w, o, full - (i & 1 ? 0 : 200)) && ok;
        if (before && job.running && print_calls > before) ++changes;
    }
    for (i = 0; i < 3000 && job.running; ++i) { messages(w, o); Delay(1); }
    if (job.running) return 20; /* it still uses the object */
    ok = save_printed(name, "async") && ok;
    fprintf(log, "layouts-while-printing=%d\n%s\n", changes, ok ? "complete" : "incomplete");
    fclose(log);
    RemoveDTObject(w, o);
    DisposeDTObject(o);
    CloseWindow(w);
    DeleteIORequest((struct IORequest *)io);
    DeleteMsgPort(port);
    FreeMem((char *)device - device->lib_NegSize, device->lib_NegSize + device->lib_PosSize);
    return ok ? 0 : 10;
}

/* ---- allocation failures (module built with AMDT_TEST_FAULTS) ---- */

static ULONG checksum(Object *o)
{
    struct List *list = (struct List *)get(o, TDTA_LineList);
    struct Line *line;
    ULONG sum = 5381, i;
    ForeachNode(list, line) {
        sum = sum * 33 + line->ln_XOffset + line->ln_Flags;
        for (i = 0; i < line->ln_TextLen; ++i) sum = sum * 33 + ((UBYTE *)line->ln_Text)[i];
    }
    return sum;
}

static void relayout(struct Window *w, Object *o)
{
    struct gpLayout msg;
    msg.MethodID = DTM_PROCLAYOUT; msg.gpl_GInfo = NULL; msg.gpl_Initial = TRUE;
    DoDTMethodA(o, w, NULL, (Msg)&msg);
}

static int faults(const char *file)
{
    static struct MemoryFaults f;
    struct Window *w;
    Object *o;
    ULONG before = 0, wide, narrow;
    int n, pass, refused = 0, opened = 0, kept = 0, changed = 0, full, ok;
    f.port.mp_Node.ln_Name = MEMORY_FAULTS_PORT;
    f.port.mp_Flags = PA_IGNORE;
    NewList(&f.port.mp_MsgList);
    AddPort(&f.port);

    /* Each sweep runs twice: the first lets caches and message pools grow. */
    for (pass = 0; pass < 2; ++pass) {
        refused = opened = 0;
        before = AvailMem(MEMF_ANY);
        for (n = 1; n < 5000; ++n) {
            f.hits = 0; f.countdown = n;
            o = NewDTObject((APTR)file, TAG_DONE);
            f.countdown = 0;
            ok = o != NULL;
            if (o) DisposeDTObject(o);
            if (!f.hits) break;
            if (ok) ++opened; else ++refused;
        }
    }
    printf("open refused=%d opened=%d last=%s lost=%ld\n", refused, opened, ok ? "ok" : "error",
           (long)(before - AvailMem(MEMF_ANY)));

    if (!(w = window()) || !(o = show(w, file)) || !settle(w, o)) { RemPort(&f.port); return 20; }
    full = w->Width;
    wide = checksum(o);
    for (pass = 0; pass < 2; ++pass) {
        kept = changed = 0;
        before = AvailMem(MEMF_ANY);
        for (n = 1; n < 5000; ++n) {
            f.hits = 0; f.countdown = n;
            relayout(w, o);
            f.countdown = 0;
            messages(w, o);
            if (checksum(o) != wide) ++changed; else if (f.hits) ++kept;
            if (!f.hits) break;
        }
    }
    printf("layout kept=%d changed=%d lost=%ld\n", kept, changed, (long)(before - AvailMem(MEMF_ANY)));

    /* The same on the layout process, then a layout that has memory. */
    f.hits = 0; f.countdown = 1;
    resize(w, full - 250);
    ok = resized(w, o, full - 250);
    narrow = checksum(o);
    printf("resize settled=%d hits=%ld kept=%d\n", ok, (long)f.hits, narrow == wide);
    f.countdown = 0;
    resize(w, full - 260);
    ok = resized(w, o, full - 260);
    printf("recovery settled=%d changed=%d\n", ok, checksum(o) != wide);
    RemoveDTObject(w, o); DisposeDTObject(o); CloseWindow(w);
    RemPort(&f.port);
    return 0;
}

static int wait_window(const char *text)
{
    int i, found = 0;
    for (i = 0; i < 300 && !found; ++i) {
        struct Screen *s;
        struct Window *w;
        ULONG lock = LockIBase(0);
        for (s = IntuitionBase->FirstScreen; s; s = s->NextScreen)
            for (w = s->FirstWindow; w; w = w->NextWindow)
                if (w->Title && strstr((char *)w->Title, text)) found = 1;
        UnlockIBase(lock);
        Delay(5);
    }
    return found ? 0 : 10;
}

int main(int argc, char **argv)
{
    int rc = 20;
    if (argc < 3) return 20;
    if (!(DataTypesBase = OpenLibrary("datatypes.library", 39))) return 20;
    if (!strcmp(argv[1], "view") && (argc == 4 || argc == 6)) {
        static struct TextAttr font;
        if (argc == 6) { font.ta_Name = argv[4]; font.ta_YSize = atoi(argv[5]); wanted_font = &font; }
        rc = view(argv[2], argv[3]);
    } else if (!strcmp(argv[1], "mouse") && argc == 5) rc = mouse(argv[2], argv[3], argv[4]);
    else if (!strcmp(argv[1], "print") && argc == 4) rc = print(argv[2], argv[3]);
    else if (!strcmp(argv[1], "clip")) rc = clip(argv[2]);
    else if (!strcmp(argv[1], "faults")) rc = faults(argv[2]);
    else if (!strcmp(argv[1], "stress") && argc == 4) rc = stress(argv[2], atoi(argv[3]));
    else if (!strcmp(argv[1], "shot")) rc = shot(argv[2]) ? 0 : 10;
    else if (!strcmp(argv[1], "window")) rc = wait_window(argv[2]);
    CloseLibrary(DataTypesBase);
    return rc;
}
