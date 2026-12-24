/* AROS guest test for markdown.datatype in a real window.
 *   dtview view FILE NAME [FONT SIZE]  open, resize, scroll, copy, save, dispose
 *   dtview mouse FILE SHORT NOROWS     select with the mouse
 *   dtview print FILE NAME   print, also while the object is resized
 *   dtview clip FILE         open FILE's text from the clipboard
 *   dtview copy FILE IFF     copy and save the whole document, without a window
 *   dtview faults FILE       fail each allocation of the class in turn
 *   dtview rich FILE STEPS   the view: pictures, mouse steps of host_view, reflow
 *   dtview several FILE...   objects in windows of their own, resized together
 *   dtview catfaults X       refuse memory while the font catalogue is read
 *   dtview richfaults FILE   refuse memory to the view: right picture or text
 *   dtview fonts FILE        time and memory of a first object with the fonts of
 *                            the image (substitutes) and with Vera alone
 *   dtview perf X            first and later objects, class, layout, drawing:
 *                            SYS:latin.md, SYS:rich.md, SYS:big.md, SYS:vera
 *   dtview cost FILE         time of layout and scrolling, memory of an object
 *   dtview look FILE NAME [FONT SIZE]  pictures from the top to the end; and is what
 *                            scrolling moves the same as a new drawing, also
 *                            with a part of the window hidden? The same for
 *                            what the mouse selects
 *   dtview expunge NAME      a class loaded by an earlier program leaves; is the C
 *                            library of this program still whole?
 *   dtview flush FILE        the unused class leaves with all its memory
 *   dtview stress FILE N     open and dispose N times while layout runs
 *   dtview shot NAME         ask the host for a screenshot
 *   dtview keys TEXT N       keys typed at that window: N times Tab to a link, and
 *                           selections, to SYS:out/keys.log
 *   dtview links FILE        links of the text: keys, clicks, going back, new layouts
 *   dtview linkkeys TEXT N   the same keys and a click, typed at that window
 *   dtview weblinks FILE NAME missing|open  follow every link of the file by key and
 *                            the first by mouse; is openurl.library asked once for
 *                            each that it may have, and the user told without it?
 *   dtview gotlink ADDRESS   the browser and mailer of that test
 *   dtview window TEXT       wait for a window whose title contains TEXT
 * Results go to SYS:out/. */
#include <stdio.h>
#include <sys/time.h>
#include <stdlib.h>
#include <string.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <dos/var.h>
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
#include <libraries/openurl.h>
#include <proto/openurl.h>
#include <cybergraphx/cybergraphics.h>
#include <proto/cybergraphics.h>
#ifdef __mc68000__
#include <devices/input.h>
#include <devices/inputevent.h>
#include <devices/rawkeycodes.h>
#include <clib/alib_protos.h>
#endif

#include "memory_faults.h"

struct Library *DataTypesBase, *CyberGfxBase;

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
#ifdef __mc68000__
#define PATIENCE 30000 /* ticks: ten minutes */
#else
#define PATIENCE 1000
#endif
static int settle(struct Window *w, Object *o)
{
    int quiet = 0, i;
    for (i = 0; i < PATIENCE; ++i) {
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

#ifdef __mc68000__
/* The mouse of an emulated Amiga is relative, so the host cannot place it:
 * here the same words of xdotool become events of input.device. */
static void event(struct IOStdReq *io, UBYTE class, UWORD code, UWORD qualifier, int x, int y)
{
    struct InputEvent e;
    struct IEPointerPixel pixel;
    memset(&e, 0, sizeof(e));
    e.ie_Class = class; e.ie_Code = code; e.ie_Qualifier = qualifier;
    CurrentTime(&e.ie_TimeStamp.tv_secs, &e.ie_TimeStamp.tv_micro);
    if (class == IECLASS_NEWPOINTERPOS) {
        pixel.iepp_Screen = IntuitionBase->ActiveScreen;
        pixel.iepp_Position.X = x; pixel.iepp_Position.Y = y;
        e.ie_SubClass = IESUBCLASS_PIXEL;
        e.ie_EventAddress = &pixel;
    }
    io->io_Command = IND_WRITEEVENT;
    io->io_Data = &e; io->io_Length = sizeof(e); io->io_Flags = 0;
    DoIO((struct IORequest *)io);
}

static int inject(const char *input)
{
    static const struct { const char *name; UWORD code; } codes[] = {
        { "Tab", 0x42 }, { "Return", 0x44 }, { "BackSpace", 0x41 }, { "Home", RAWKEY_HOME }, { "Down", CURSORDOWN },
        { "Right", CURSORRIGHT }, { "a", 0x20 }, { "c", 0x33 },
        { "n", 0x36 }, { "e", 0x12 }, { "d", 0x22 }, { "l", 0x28 }, { "Escape", 0x45 }
    };
    static const struct { const char *name; UWORD flag; } held_with[] = {
        { "shift+", IEQUALIFIER_LSHIFT }, { "ctrl+", IEQUALIFIER_CONTROL }, { "Super_R+", IEQUALIFIER_RCOMMAND }
    };
    enum { CODES = sizeof(codes) / sizeof(codes[0]) };
    static int warm;
    char words[1024], *word;
    int typing = 0, ok = 0, x, y, i;
    UWORD held = 0;
    struct MsgPort *port = CreateMsgPort();
    struct IOStdReq *io = (struct IOStdReq *)CreateIORequest(port, sizeof(*io));
    if (!io || OpenDevice("input.device", 0, (struct IORequest *)io, 0)) return 0;
    snprintf(words, sizeof(words), "%s", input);
    for (ok = 1, word = strtok(words, " "); word && ok; word = strtok(NULL, " ")) {
        if (!strcmp(word, "key")) typing = 1;
        else if (!strcmp(word, "search")) { while (word && strcmp(word, "windowfocus")) word = strtok(NULL, " "); }
        else if (!strcmp(word, "sleep")) { strtok(NULL, " "); Delay(4); typing = 0; }
        else if (!strcmp(word, "mousemove")) {
            x = atoi(strtok(NULL, " ")); y = atoi(strtok(NULL, " ")); typing = 0;
            if (!warm) { /* the first press after booting takes the pointer to the corner: let it be this one */
                event(io, IECLASS_NEWPOINTERPOS, 0, 0, IntuitionBase->ActiveWindow->LeftEdge + 60, IntuitionBase->ActiveWindow->TopEdge + 5);
                event(io, IECLASS_RAWMOUSE, IECODE_LBUTTON, IEQUALIFIER_LEFTBUTTON, 0, 0); Delay(5);
                event(io, IECLASS_RAWMOUSE, IECODE_LBUTTON | IECODE_UP_PREFIX, 0, 0, 0); Delay(60);
                warm = 1;
            }
            event(io, IECLASS_NEWPOINTERPOS, 0, held, x, y);
        }
        else if (!strcmp(word, "mousedown")) { strtok(NULL, " "); held = IEQUALIFIER_LEFTBUTTON; event(io, IECLASS_RAWMOUSE, IECODE_LBUTTON, held, 0, 0); }
        else if (!strcmp(word, "mouseup")) { strtok(NULL, " "); held = 0; event(io, IECLASS_RAWMOUSE, IECODE_LBUTTON | IECODE_UP_PREFIX, 0, 0, 0); }
        else if (typing) {
            const char *name = word;
            UWORD with = 0;
            for (i = 0; i < 3; ++i)
                if (!strncmp(name, held_with[i].name, strlen(held_with[i].name))) { with |= held_with[i].flag; name += strlen(held_with[i].name); }
            for (i = 0; i < CODES && strcmp(name, codes[i].name); ++i) ;
            if (i == CODES) { ok = 0; break; }
            event(io, IECLASS_RAWKEY, codes[i].code, with, 0, 0);
            event(io, IECLASS_RAWKEY, codes[i].code | IECODE_UP_PREFIX, with, 0, 0);
            Delay(2);
        }
        else ok = 0;
    }
    CloseDevice((struct IORequest *)io);
    DeleteIORequest((struct IORequest *)io); DeleteMsgPort(port);
    return ok;
}
#endif

/* Ask the host for a screenshot, or to run xdotool with these arguments. */
static int host(const char *name, const char *input)
{
    char path[128], request[128];
    int i;
    FILE *f;
    BPTR lock;
#ifdef __mc68000__
    if (*input) return inject(input);
#endif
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
    struct Screen *s = LockPubScreen(NULL);
    int height = s ? s->Height - 20 - s->WBorTop - s->Font->ta_YSize - 1 - 20 : 380; /* an Amiga has 256 or fewer */
    struct Window *w = OpenWindowTags(NULL, WA_PubScreen, (IPTR)s, WA_Title, (IPTR)"dtview", WA_Left, 10, WA_Top, 20,
        WA_InnerWidth, 560, WA_InnerHeight, height < 380 ? height : 380, WA_MinWidth, 80, WA_MinHeight, 60,
        WA_MaxWidth, ~0, WA_MaxHeight, ~0, WA_SizeGadget, TRUE, WA_DragBar, TRUE,
        WA_DepthGadget, TRUE, WA_Activate, TRUE, WA_SimpleRefresh, TRUE,
        WA_IDCMP, IDCMP_IDCMPUPDATE | IDCMP_NEWSIZE | IDCMP_REFRESHWINDOW, TAG_DONE);
    if (s) UnlockPubScreen(NULL, s);
    return w;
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

/* Twice `count` rounds. What AROS takes once and keeps shows in the first half
 * only; what is lost in every round shows in both, so the second one counts. */
static int stress(const char *file, int count)
{
    LONG before = 0, middle = 0, after;
    int i;
    for (i = 0; i < 2 * count + 2; ++i) {
        struct Window *w;
        Object *o;
        if (i == 2 + count) middle = AvailMem(MEMF_ANY);
        if (i == 2) before = AvailMem(MEMF_ANY); /* after two warm-up rounds */
        if (!(w = window())) return 20;
        if (!(o = show(w, file))) { CloseWindow(w); return 20; }
        if (i & 1) { resize(w, w->Width - 200); Delay(1); messages(w, o); }
        RemoveDTObject(w, o);
        DisposeDTObject(o);
        CloseWindow(w);
    }
    after = AvailMem(MEMF_ANY);
    printf("%s rounds=%d lost=%ld first=%ld\n", file, count, (long)(middle - after), (long)(before - middle));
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
static LONG clip_get_chunk(LONG id, char *text, LONG size)
{
    struct IFFHandle *iff = AllocIFF();
    LONG length = -1;
    if (!iff) return -1;
    if ((iff->iff_Stream = (IPTR)OpenClipboard(0))) {
        InitIFFasClip(iff);
        if (!OpenIFF(iff, IFFF_READ)) {
            if (!StopChunk(iff, MAKE_ID('F','T','X','T'), id) && !ParseIFF(iff, IFFPARSE_SCAN))
                length = ReadChunkBytes(iff, text, size);
            CloseIFF(iff);
        }
        CloseClipboard((struct ClipboardHandle *)iff->iff_Stream);
    }
    FreeIFF(iff);
    return length;
}

static LONG clip_get(char *text, LONG size) { return clip_get_chunk(MAKE_ID('C','H','R','S'), text, size); }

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

/* The whole document, from an object that no window shows. */
static int copy(const char *file, const char *iff)
{
    Object *o = NewDTObject((APTR)file, TAG_DONE);
    struct dtGeneral copy;
    struct dtWrite save;
    IPTR done;
    if (!o) return 20;
    copy.MethodID = DTM_COPY; copy.dtg_GInfo = NULL;
    DoMethodA(o, (Msg)&copy);
    save.MethodID = DTM_WRITE; save.dtw_GInfo = NULL; save.dtw_Mode = DTWM_IFF; save.dtw_AttrList = NULL;
    if (!(save.dtw_FileHandle = Open(iff, MODE_NEWFILE))) return 20;
    done = DoMethodA(o, (Msg)&save);
    Close(save.dtw_FileHandle);
    DisposeDTObject(o);
    return done ? 0 : 10;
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
    n = clip_get_chunk(MAKE_ID('U','T','F','8'), text, sizeof(text));
    if (n >= 0) fputs("\tUTF8:", log);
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
    Delay(60);
    if (!place(w, o, "Topo", &x1, &y1) || !place(w, o, "aqui", &x2, &y2)) return 20;
    drag(log, w, o, "unicode", x1, y1, x2, y2);
    Delay(60);
    if (!place(w, o, "all:", &x1, &y1) || !place(w, o, "cc", &x2, &y2)) return 20;
    drag(log, w, o, "makefile", x1, y1, x2, y2);
    Delay(60);
    if (!place(w, o, "fim", &x1, &y1)) return 20;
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

/* ---- the rich view ---- */

#define VIEW_UNIT 18 /* VIEW_VERT_UNIT: tells the view from text */

static int is_rich(Object *o) { return info(o)->si_VertUnit == VIEW_UNIT; }

/* What of the object is on the screen: AROS lets a window go over its edge, and
 * reading there gives whatever the memory after the bitmap holds. */
static struct IBox on_screen(struct Window *w, Object *o)
{
    struct IBox b = *(struct IBox *)get(o, DTA_Domain);
    if (w->LeftEdge + b.Left + b.Width > w->WScreen->Width) b.Width = w->WScreen->Width - w->LeftEdge - b.Left;
    if (w->TopEdge + b.Top + b.Height > w->WScreen->Height) b.Height = w->WScreen->Height - w->TopEdge - b.Top;
    return b;
}

static ULONG window_pixels(struct Window *w, Object *o)
{
    struct IBox d = on_screen(w, o);
    ULONG *p = d.Width > 0 && d.Height > 0 ? AllocVec(d.Width * d.Height * 4, MEMF_ANY) : NULL, sum = 5381;
    int i;
    if (!p) return 0;
    ReadPixelArray(p, 0, 0, d.Width * 4, w->RPort, d.Left, d.Top, d.Width, d.Height, RECTFMT_ARGB32);
    for (i = 0; i < d.Width * d.Height; ++i) sum = (sum ^ p[i]) * 16777619u;
    FreeVec(p);
    return sum;
}

/* The picture itself, for a comparison that failed. */
static void keep_pixels(struct Window *w, Object *o, const char *name)
{
    struct IBox d = on_screen(w, o);
    UBYTE *p = AllocVec(d.Width * d.Height * 3, MEMF_ANY);
    FILE *f = p ? fopen(name, "w") : NULL;
    if (f) {
        ReadPixelArray(p, 0, 0, d.Width * 3, w->RPort, d.Left, d.Top, d.Width, d.Height, RECTFMT_RGB);
        fprintf(f, "P6 %d %d 255\n", d.Width, d.Height);
        fwrite(p, 3, d.Width * d.Height, f);
        fclose(f);
    }
    FreeVec(p);
}

static void rich_state(FILE *log, struct Window *w, Object *o, const char *part)
{
    struct IBox *d = (struct IBox *)get(o, DTA_Domain);
    char name[64];
    fprintf(log, "%s rich=%d x=%d y=%d width=%d height=%d top=%ld total=%ld visible=%ld\n", part, is_rich(o),
            w->LeftEdge + d->Left, w->TopEdge + d->Top, d->Width, d->Height, (long)get(o, DTA_TopVert),
            (long)get(o, DTA_TotalVert), (long)get(o, DTA_VisibleVert));
    fflush(log);
    snprintf(name, sizeof(name), "rich-%s", part);
    shot(name);
}

/* ---- the keyboard, in the window of another program ---- */

static struct Window *window_of(const char *text)
{
    struct Screen *s = LockPubScreen(NULL);
    struct Window *w, *found = NULL;
    ULONG lock = LockIBase(0);
    if (s) for (w = s->FirstWindow; w; w = w->NextWindow) if (w->Title && strstr((char *)w->Title, text)) found = w;
    UnlockIBase(lock);
    if (s) UnlockPubScreen(NULL, s);
    return found; /* the test ends before that program does */
}

static ULONG inner_pixels(struct Window *w)
{
    int width = w->Width - w->BorderLeft - w->BorderRight, height = w->Height - w->BorderTop - w->BorderBottom, i;
    ULONG *pixels = malloc(width * height * 4), hash = 2166136261u;
    if (!pixels) return 0;
    ReadPixelArray(pixels, 0, 0, width * 4, w->RPort, w->BorderLeft, w->BorderTop, width, height, RECTFMT_ARGB);
    for (i = 0; i < width * height; ++i) hash = (hash ^ (pixels[i] & 0xffffff)) * 16777619u;
    free(pixels);
    return hash;
}

/* The picture once it has been the same for a while, at most 4 seconds. */
static ULONG quiet_pixels(struct Window *w)
{
    ULONG hash = inner_pixels(w), next;
    int same = 0, i;
    for (i = 0; i < 100 && same < 8; ++i) {
        Delay(2);
        next = inner_pixels(w);
        same = next == hash ? same + 1 : 0;
        hash = next;
    }
    return hash;
}

static void key(FILE *log, struct Window *w, const char *name, const char *input)
{
    static char text[16384];
    int ok = host(name, input), active;
    ULONG hash = quiet_pixels(w);
    LONG n, i;
    /* a copy is made by another process: wait for it */
    for (i = 0; i < 25 && (n = clip_get_chunk(MAKE_ID('U','T','F','8'), text, sizeof(text))) < 0 && strstr(name, "copy"); ++i) Delay(2);
    active = IntuitionBase->ActiveWindow == w;
    fprintf(log, "%s\t%s\t%08lx\t%d\t%ld\t", name, ok && active ? "ok" : "timeout", (unsigned long)hash, (int)w->MouseX >= 0, (long)n);
    for (i = 0; i < n && i < 60; ++i) fputs(text[i] == '\n' ? "\\n" : text[i] == '\t' ? "\\t" : (char[]){ text[i], 0 }, log);
    fputc('\n', log);
    fflush(log);
}

/* ---- links when shown as text ---- */

static void link_state(FILE *log, struct Window *w, Object *o, const char *name)
{
    int quiet = settle(w, o), x = 0, y = 0;
    struct IBox *domain = (struct IBox *)get(o, DTA_Domain);
    int seen = place(w, o, "meio", &x, &y);
    y -= w->TopEdge + domain->Top;
    fprintf(log, "%s\t%d\t%08lx\t%ld\t%ld\t%d\n", name, quiet, (unsigned long)quiet_pixels(w),
            (long)get(o, DTA_TopVert), (long)get(o, DTA_TopHoriz), seen && y >= 0 && y < domain->Height);
    fflush(log);
}

static void trigger(struct Window *w, Object *o, ULONG function, int times)
{
    struct dtTrigger msg = { DTM_TRIGGER, NULL, function, NULL };
    while (times--) { DoDTMethodA(o, w, NULL, (Msg)&msg); messages(w, o); }
}

static int links(const char *file)
{
    struct Window *w = window();
    FILE *log = fopen("SYS:out/links.log", "w");
    Object *o;
    char input[256];
    int i, x, y, full;
    static const char *const click[] = { "ir ao fim", "nada", "fora" };
    if (!w || !log || !(o = show(w, file)) || !settle(w, o)) return 20;
    full = w->Width;
    ActivateWindow(w);
    host("links-focus", "search --onlyvisible --name AROS windowfocus mousemove 700 550");
    link_state(log, w, o, "start");
    trigger(w, o, STM_NEXT_FIELD, 1); link_state(log, w, o, "tab1"); shot("links-tab1");
    trigger(w, o, STM_NEXT_FIELD, 3); link_state(log, w, o, "tab4"); shot("links-tab4");
    trigger(w, o, STM_ACTIVATE_FIELD, 1); link_state(log, w, o, "open");
    trigger(w, o, STM_RETRACE, 1); link_state(log, w, o, "back");
    trigger(w, o, STM_PREV_FIELD, 1); link_state(log, w, o, "previous");
    trigger(w, o, STM_NEXT_FIELD, 1); link_state(log, w, o, "next");
    /* from a place to the right, where the code block is wide */
    SetDTAttrs(o, w, NULL, DTA_TopHoriz, 20, TAG_DONE); link_state(log, w, o, "right");
    trigger(w, o, STM_ACTIVATE_FIELD, 1); link_state(log, w, o, "right-open");
    trigger(w, o, STM_RETRACE, 1); link_state(log, w, o, "right-back");
    /* two links in cells of one row, both wrapped, then one in a paragraph */
    trigger(w, o, STM_NEXT_FIELD, 1); link_state(log, w, o, "cell1"); shot("links-cell");
    trigger(w, o, STM_NEXT_FIELD, 1); link_state(log, w, o, "cell2");
    trigger(w, o, STM_NEXT_FIELD, 1); link_state(log, w, o, "last"); shot("links-last");
    trigger(w, o, STM_NEXT_FIELD, 1); link_state(log, w, o, "round");
    /* the place to go back to survives a new layout */
    trigger(w, o, STM_NEXT_FIELD, 3); link_state(log, w, o, "again");
    trigger(w, o, STM_ACTIVATE_FIELD, 1);
    resize(w, full - 300);
    if (!resized(w, o, full - 300)) return 20;
    trigger(w, o, STM_RETRACE, 1); link_state(log, w, o, "narrow-back"); shot("links-narrow");
    i = place(w, o, "Par\xe1grafo 22", &x, &y); /* it was on the third row */
    fprintf(log, "paragraph\t%d\t\t%d\t0\t0\n", i, y - w->TopEdge - (int)((struct IBox *)get(o, DTA_Domain))->Top);
    resize(w, full);
    if (!resized(w, o, full)) return 20;
    link_state(log, w, o, "wide");
    /* scrolled away from it: the next one is the first in view */
    SetDTAttrs(o, w, NULL, DTA_TopVert, 0, DTA_TopHoriz, 0, TAG_DONE); settle(w, o);
    trigger(w, o, STM_NEXT_FIELD, 1); link_state(log, w, o, "from-view");
    /* the mouse */
    for (i = 0; i < 3; ++i) {
        char name[32];
        if (!place(w, o, click[i], &x, &y)) return 20;
        snprintf(input, sizeof(input), "mousemove %d %d " PAUSE "mousedown 1 " PAUSE "mouseup 1 " PAUSE "mousemove 700 550", x + 8, y);
        snprintf(name, sizeof(name), "links-click%d", i);
        host(name, input); link_state(log, w, o, name + 6);
        if (!i) { trigger(w, o, STM_RETRACE, 1); link_state(log, w, o, "click-back"); }
        Delay(60); /* not a double click */
    }
    if (!place(w, o, "ir ao fim", &x, &y)) return 20;
    snprintf(input, sizeof(input), "mousemove %d %d " PAUSE "mousedown 1 " PAUSE "mousemove %d %d " PAUSE "mousemove %d %d "
             PAUSE "mouseup 1 " PAUSE "mousemove 700 550", x, y, x + 30, y, x + 8, y);
    host("links-drag", input); link_state(log, w, o, "drag");
    /* more places than are kept */
    trigger(w, o, STM_NEXT_FIELD, 1);
    for (i = 0; i < 20; ++i) {
        SetDTAttrs(o, w, NULL, DTA_TopVert, i % 3, TAG_DONE);
        trigger(w, o, STM_ACTIVATE_FIELD, 1);
    }
    trigger(w, o, STM_RETRACE, 16); link_state(log, w, o, "back16");
    trigger(w, o, STM_RETRACE, 1); link_state(log, w, o, "back17");
    RemoveDTObject(w, o); DisposeDTObject(o); CloseWindow(w);
    fputs("complete\n", log);
    fclose(log);
    return 0;
}

static int linkkeys(const char *title, const char *tabs)
{
    struct Window *w = window_of(title);
    FILE *log = fopen("SYS:out/linkkeys.log", "w");
    char input[1024];
    int i, n = atoi(tabs);
    if (!w || !log || n < 1 || n > 60) return 20;
    ActivateWindow(w);
    key(log, w, "keys-start", "search --onlyvisible --name AROS windowfocus mousemove 700 550");
    strcpy(input, "key");
    for (i = 0; i < n; ++i) strcat(input, " Tab");
    key(log, w, "keys-tab", input); shot("linkkeys-tab");
    key(log, w, "keys-return", "key Return"); shot("linkkeys-return");
    key(log, w, "keys-back", "key BackSpace");
    key(log, w, "keys-previous", "key shift+Tab");
    key(log, w, "keys-next", "key Tab");
    key(log, w, "keys-home", "key Home");
    snprintf(input, sizeof(input), "mousemove %d %d sleep 0.06 mousedown 1 sleep 0.06 mouseup 1 mousemove 700 550",
             w->LeftEdge + w->BorderLeft + 30, w->TopEdge + w->BorderTop + 8);
    key(log, w, "keys-click", input); shot("linkkeys-click");
    key(log, w, "keys-click-back", "key BackSpace");
    fputs("complete\n", log);
    fclose(log);
    return 0;
}

static int keys(const char *title, const char *tabs)
{
    struct Window *w = window_of(title);
    FILE *log = fopen("SYS:out/keys.log", "w");
    char input[1024], name[32];
    int i, n = atoi(tabs), x, y;
    if (!w || !log || n < 1 || n > 60) return 20;
    ActivateWindow(w);
    key(log, w, "keys-start", "search --onlyvisible --name AROS windowfocus");
    strcpy(input, "key");
    for (i = 0; i < n; ++i) strcat(input, " Tab");
    key(log, w, "keys-tab", input);
    shot("keys-focus");
    key(log, w, "keys-return", "key Return");
    shot("keys-opened");
    key(log, w, "keys-back", "key BackSpace");
    key(log, w, "keys-previous", "key shift+Tab");
    key(log, w, "keys-next", "key Tab");
    key(log, w, "keys-home", "key Home");
    key(log, w, "keys-plain-down", "key Down");
    key(log, w, "keys-plain-home", "key Home");
    /* in the first paragraph, below the title */
    x = w->LeftEdge + w->BorderLeft + 60; y = w->TopEdge + w->BorderTop + 60;
    snprintf(input, sizeof(input), "mousemove %d %d sleep 0.06 mousedown 1 sleep 0.06 mouseup 1", x, y);
    key(log, w, "keys-click", input);
    key(log, w, "keys-extend", "key shift+Right shift+Right shift+Right shift+Right shift+Right");
    key(log, w, "keys-active-down", "key Down"); /* not for the object: the window scrolls */
    key(log, w, "keys-active-home", "key Home");
    clip_put("none", 4);
    key(log, w, "keys-extend-copy", "key Super_R+c");
    key(log, w, "keys-scroll", "key Down");
    key(log, w, "keys-home2", "key Home");
    key(log, w, "keys-click2", input);
    key(log, w, "keys-down", "key shift+Down");
    shot("keys-selected");
    key(log, w, "keys-all", "key ctrl+a");
    shot("keys-all");
    clip_put("none", 4);
    key(log, w, "keys-all-copy", "key Super_R+c");
    for (i = 0; i < 3; ++i) { /* the focus goes round without a click as well */
        snprintf(name, sizeof(name), "keys-more%d", i);
        key(log, w, name, "key Tab");
    }
    fputs("complete\n", log);
    fclose(log);
    return 0;
}

static int rich(const char *file, const char *steps)
{
    struct Window *w = window();
    FILE *log = fopen("SYS:out/rich.log", "w"), *list = fopen(steps, "r"), *mlog = fopen("SYS:out/rich-mouse.log", "w");
    char line[512], input[512], name[32];
    int top, x1, y1, x2, y2, hold, full;
    ULONG before;
    Object *o;
    if (!w || !log || !list || !mlog || !(o = show(w, file)) || !settle(w, o)) return 20;
    full = w->Width;
    ActivateWindow(w);
    rich_state(log, w, o, "open");
    SetDTAttrs(o, w, NULL, DTA_TopVert, 7, TAG_DONE);
    settle(w, o); rich_state(log, w, o, "scrolled");
    /* Another window over it and gone: the damage is drawn again. */
    before = window_pixels(w, o);
    {
        struct Window *over = OpenWindowTags(NULL, WA_Left, 60, WA_Top, 80, WA_Width, 200, WA_Height, 150, TAG_DONE);
        struct IntuiMessage *m;
        int i;
        Delay(10);
        if (over) CloseWindow(over);
        for (i = 0; i < 25; ++i) {
            while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
                if (m->Class == IDCMP_REFRESHWINDOW) { BeginRefresh(w); EndRefresh(w, TRUE); RefreshDTObjects(o, w, NULL, TAG_DONE); }
                ReplyMsg((struct Message *)m);
            }
            Delay(1);
        }
        fprintf(log, "damage repaired=%d\n", window_pixels(w, o) == before);
    }
    ActivateWindow(w);

    while (fgets(line, sizeof(line), list)) {
        struct dtGeneral clear;
        if (sscanf(line, "%31s %d %d %d %d %d %d", name, &top, &x1, &y1, &x2, &y2, &hold) != 7) continue;
        Delay(60); /* not a double click with the last step */
        clear.MethodID = DTM_CLEARSELECTED; clear.dtg_GInfo = NULL;
        DoDTMethodA(o, w, NULL, (Msg)&clear);
        SetDTAttrs(o, w, NULL, DTA_TopVert, top, TAG_DONE);
        settle(w, o);
        {
            struct IBox *d = (struct IBox *)get(o, DTA_Domain);
            int dx = w->LeftEdge + d->Left, dy = w->TopEdge + d->Top;
            if (!strcmp(name, "word"))
                snprintf(input, sizeof(input), "mousemove %d %d " "sleep 0.06 mousedown 1 sleep 0.06 mouseup 1 sleep 0.06 "
                         "mousedown 1 sleep 0.06 mouseup 1 sleep 0.06 ", dx + x1, dy + y1);
            else if (x1 == x2 && y1 == y2)
                snprintf(input, sizeof(input), "mousemove %d %d sleep 0.06 mousedown 1 sleep 0.06 mouseup 1 sleep 0.06 ", dx + x1, dy + y1);
            else
                snprintf(input, sizeof(input), "mousemove %d %d sleep 0.06 mousedown 1 sleep 0.06 mousemove %d %d sleep 0.06 "
                         "mousemove %d %d sleep %d.1 mouseup 1 sleep 0.06 ", dx + x1, dy + y1,
                         dx + (x1 + x2) / 2, dy + (y1 + y2) / 2, dx + x2, dy + y2, hold);
        }
        mouse_result(mlog, w, o, name, input);
        fprintf(mlog, "%s-top\t%ld\t\n", name, (long)get(o, DTA_TopVert));
        fflush(mlog);
        if (!strcmp(name, "drag")) {
            BPTR fh = Open("SYS:out/rich.sel", MODE_NEWFILE);
            struct dtWrite msg;
            msg.MethodID = DTM_WRITE; msg.dtw_GInfo = NULL; msg.dtw_FileHandle = fh; msg.dtw_Mode = DTWM_RAW; msg.dtw_AttrList = NULL;
            DoDTMethodA(o, w, NULL, (Msg)&msg);
            Close(fh);
            rich_state(log, w, o, "drag");
        }
    }
    {
        struct dtGeneral clear;
        clear.MethodID = DTM_CLEARSELECTED; clear.dtg_GInfo = NULL;
        DoDTMethodA(o, w, NULL, (Msg)&clear);
    }
    SetDTAttrs(o, w, NULL, DTA_TopVert, 0, TAG_DONE);
    resize(w, full - 100); Delay(2); messages(w, o);
    resize(w, full - 200); resized(w, o, full - 200); rich_state(log, w, o, "narrow");
    SetDTAttrs(o, w, NULL, DTA_TopVert, get(o, DTA_TotalVert) - get(o, DTA_VisibleVert), TAG_DONE);
    settle(w, o); rich_state(log, w, o, "end");
    resize(w, full); resized(w, o, full); rich_state(log, w, o, "again");
    {   /* without a selection: the source, and the whole document as text */
        BPTR fh = Open("SYS:out/rich.raw", MODE_NEWFILE);
        struct dtWrite msg;
        struct dtGeneral copy;
        static char text[8192];
        LONG n;
        msg.MethodID = DTM_WRITE; msg.dtw_GInfo = NULL; msg.dtw_FileHandle = fh; msg.dtw_Mode = DTWM_RAW; msg.dtw_AttrList = NULL;
        DoDTMethodA(o, w, NULL, (Msg)&msg);
        Close(fh);
        clip_put("none", 4);
        copy.MethodID = DTM_COPY; copy.dtg_GInfo = NULL;
        DoDTMethodA(o, w, NULL, (Msg)&copy);
        Delay(25);
        n = clip_get(text, sizeof(text));
        fprintf(log, "document copied=%ld rich=%d\n", (long)n, is_rich(o));
    }
    fputs("complete\n", log);
    fclose(log); fclose(mlog); fclose(list);
    RemoveDTObject(w, o); DisposeDTObject(o); CloseWindow(w);
    return 0;
}

/* Intuition moves it later, on a slow machine much later. */
static void to_front(struct Window *w, Object *o)
{
    int i;
    WindowToFront(w);
    for (i = 0; i < 500 && w->WLayer->front; ++i) { Delay(1); messages(w, o); }
    Delay(5); messages(w, o);
}

#define SEVERAL 4
static int several(int n, char **files)
{
    static const WORD width[] = { 320, 500, 260, 560 };
    struct Window *w[SEVERAL];
    Object *o[SEVERAL];
    ULONG alone[SEVERAL];
    FILE *log = fopen("SYS:out/several.log", "w");
    char name[64];
    int i, round, good = 0, all = 0, wrong = 0;
    if (!log) return 20;
    for (i = 0; i < SEVERAL; ++i) {
        if (!(w[i] = window()) || !(o[i] = show(w[i], files[i % n]))) return 20;
        MoveWindow(w[i], i * 15, i * 12);
        resized(w[i], o[i], w[i]->Width);
    }
    for (i = 0; i < SEVERAL; ++i) { /* the picture of each, with nothing else running */
        to_front(w[i], o[i]);
        resize(w[i], width[i]); resized(w[i], o[i], width[i]);
        RefreshDTObjects(o[i], w[i], NULL, TAG_DONE);
        alone[i] = window_pixels(w[i], o[i]);
        snprintf(name, sizeof(name), "SYS:out/several-%d-alone.ppm", i);
        keep_pixels(w[i], o[i], name);
    }
    for (round = 0; round < 10; ++round) {
        for (i = 0; i < SEVERAL; ++i) resize(w[i], width[i] + 40 + round);
        Delay(round % 3);
        for (i = 0; i < SEVERAL; ++i) messages(w[i], o[i]);
        for (i = 0; i < SEVERAL; ++i) resize(w[i], width[i]);
        for (i = 0; i < SEVERAL; ++i) resized(w[i], o[i], width[i]);
        for (i = 0; i < SEVERAL; ++i) {
            to_front(w[i], o[i]);
            RefreshDTObjects(o[i], w[i], NULL, TAG_DONE);
            settle(w[i], o[i]);
            ++all;
            if (is_rich(o[i]) && window_pixels(w[i], o[i]) == alone[i]) { ++good; continue; }
            if (!(wrong & 1 << i)) {
                wrong |= 1 << i;
                snprintf(name, sizeof(name), "SYS:out/several-%d-wrong.ppm", i);
                keep_pixels(w[i], o[i], name);
            }
            /* what is wrong: the width, the place, or only what was drawn? */
            fprintf(log, "round=%d object=%d rich=%d window=%d of %d domain=%ld top=%ld total=%ld front=%d", round, i, is_rich(o[i]),
                    w[i]->Width, width[i], (long)((struct IBox *)get(o[i], DTA_Domain))->Width, (long)get(o[i], DTA_TopVert),
                    (long)get(o[i], DTA_TotalVert), !w[i]->WLayer->front);
            Delay(50); settle(w[i], o[i]);
            fprintf(log, " later=%d", window_pixels(w[i], o[i]) == alone[i]);
            RefreshDTObjects(o[i], w[i], NULL, TAG_DONE); settle(w[i], o[i]);
            fprintf(log, " again=%d\n", window_pixels(w[i], o[i]) == alone[i]);
        }
    }
    for (i = 0; i < SEVERAL; ++i) { RemoveDTObject(w[i], o[i]); DisposeDTObject(o[i]); CloseWindow(w[i]); }
    fprintf(log, "several pictures=%d equal=%d\n", all, good);
    fclose(log);
    return 0;
}

static double seconds(void)
{
    struct timeval t;
    gettimeofday(&t, NULL);
    return t.tv_sec + t.tv_usec / 1e6;
}

static Object *with_fonts(struct Window *w, const char *file, const char *directory, const char *name)
{
    ULONG before;
    double t;
    Object *o;
    SetVar("MarkdownFonts", (STRPTR)directory, -1, GVF_GLOBAL_ONLY);
    before = AvailMem(MEMF_ANY);
    t = seconds();
    if (!(o = show(w, file)) || !settle(w, o)) return NULL;
    printf("fonts %s rich=%d first_ms=%.1f memory=%ld\n", name, is_rich(o), (seconds() - t) * 1e3,
           (long)before - (long)AvailMem(MEMF_ANY));
    return o;
}

/* The first object of a font directory loads its fonts; every object stays
 * until the end, so that no set of fonts is freed in between. */
static int fonts(const char *file)
{
    struct Window *w = window();
    Object *o[3];
    int i, rc = 0;
    if (!w) return 20;
    o[0] = with_fonts(w, file, "SYS:vera", "warm");
    o[1] = with_fonts(w, file, "FONTS:TrueType", "image");
    o[2] = with_fonts(w, file, "SYS:vera/", "vera");
    DeleteVar("MarkdownFonts", GVF_GLOBAL_ONLY);
    for (i = 0; i < 3; i++)
        if (o[i]) { RemoveDTObject(w, o[i]); DisposeDTObject(o[i]); } else rc = 20;
    CloseWindow(w);
    return rc;
}

/* ---- the costs of a version, one boot each: what a first object pays and
 * what later ones do ---- */

static double opened(struct Window *w, const char *file, Object **out)
{
    double t = seconds();
    Object *o = show(w, file);
    if (!o || !settle(w, o)) { *out = NULL; return -1; }
    *out = o;
    return (seconds() - t) * 1e3 - 10 * 20; /* settle waits ten quiet ticks */
}

static void drop(struct Window *w, Object *o) { if (o) { RemoveDTObject(w, o); DisposeDTObject(o); } }

static int by_time(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y;
}

/* first: the first object of this directory; then the median of five more */
static void phase(struct Window *w, const char *directory, const char *name, const char *file)
{
    double first, next[5];
    long memory;
    ULONG before;
    Object *o;
    int i;
    SetVar("MarkdownFonts", (STRPTR)directory, -1, GVF_GLOBAL_ONLY);
    before = AvailMem(MEMF_ANY);
    first = opened(w, file, &o);
    memory = (long)before - (long)AvailMem(MEMF_ANY);
    printf("perf %s first_ms=%.1f first_memory=%ld rich=%d\n", name, first, memory, o ? is_rich(o) : -1);
    if (o) { /* the first scroll steps of that first object, against later ones: batches, as the clock moves in ticks */
        int range = get(o, DTA_TotalVert) - 25, k;
        double u, first, later;
        if (range > 0) {
            u = seconds();
            for (k = 0; k < 30; k++) SetDTAttrs(o, w, NULL, DTA_TopVert, (long)(k + 1) * (range / 3 + 1) % range, TAG_DONE);
            first = (seconds() - u) * 1e3 / 30;
            u = seconds();
            for (k = 30; k < 130; k++) SetDTAttrs(o, w, NULL, DTA_TopVert, (long)(k + 1) * (range / 3 + 1) % range, TAG_DONE);
            later = (seconds() - u) * 1e3 / 100;
            printf("perf %s first_step_ms=%.2f later_step_ms=%.2f\n", name, first, later);
        }
    }
    drop(w, o);
    for (i = 0; i < 5; i++) { next[i] = opened(w, file, &o); drop(w, o); }
    qsort(next, 5, sizeof(*next), by_time);
    printf("perf %s next_ms=%.1f\n", name, next[2]);
}

/* resize and scroll of one object, as cost does, with the fonts in place */
static void steady(struct Window *w, const char *file, const char *name)
{
    Object *o;
    ULONG before = AvailMem(MEMF_ANY);
    double t, layout, draw;
    int i, range;
    if (opened(w, file, &o) < 0) return;
    printf("perf %s object_memory=%ld\n", name, (long)before - (long)AvailMem(MEMF_ANY));
    range = get(o, DTA_TotalVert) - 25;
    t = seconds();
    for (i = 0; i < 10; ++i) {
        int width = w->Width + (i & 1 ? 100 : -100);
        resize(w, width);
        while (w->Width != width) { WaitPort(w->UserPort); messages(w, o); }
        while (info(o)->si_Flags & (DTSIF_LAYOUT | DTSIF_LAYOUTPROC)) { Delay(1); messages(w, o); }
    }
    layout = (seconds() - t) / 10;
    settle(w, o);
    t = seconds();
    for (i = 0; i < 100; ++i) SetDTAttrs(o, w, NULL, DTA_TopVert, (long)(i + 1) * (range / 3 + 1) % range, TAG_DONE);
    draw = (seconds() - t) / 100;
    printf("perf %s layout_ms=%.1f draw_ms=%.2f\n", name, layout * 1e3, draw * 1e3);
    drop(w, o);
}

static int perf(void)
{
    struct Window *w = window();
    struct Library *class;
    double t;
    if (!w) return 20;
    t = seconds();
    class = OpenLibrary("datatypes/markdown.datatype", 0);
    printf("perf class open_ms=%.1f\n", (seconds() - t) * 1e3);
    if (!class) return 20;
    phase(w, "SYS:vera", "vera-latin", "SYS:latin.md");
    phase(w, "SYS:vera", "vera-scripts", "SYS:rich.md");
    phase(w, "FONTS:TrueType", "image-latin", "SYS:latin.md");
    phase(w, "FONTS:TrueType", "image-scripts", "SYS:rich.md");
    phase(w, "FONTS:TrueType", "image-world", "SYS:world.md"); /* Arabic and Han: never all found */
    phase(w, "FONTS:TrueType", "image-world-again", "SYS:world.md");
    steady(w, "SYS:rich.md", "rich");
    steady(w, "SYS:big.md", "big");
    DeleteVar("MarkdownFonts", GVF_GLOBAL_ONLY);
    CloseLibrary(class);
    CloseWindow(w);
    return 0;
}

#ifdef __mc68000__
#define LOOKS 5 /* reading the window takes seconds there */
#else
#define LOOKS 100
#endif
/* Go on up to `most` times, but where each takes seconds end after 20 s and
 * at least `least`: a mean of ten such is good enough. */
#define ENOUGH(i, most, least) ((i) < (most) && ((i) < (least) || seconds() - t < 20))
static int cost(const char *file)
{
    struct Window *w = window();
    Object *o, *first;
    ULONG before;
    double t, first_time, open_time, resize_time, scroll_time;
    ULONG last = 0, now;
    int i, total, range, drawn = 0;
    t = seconds();
    if (!w || !(first = show(w, file)) || !settle(w, first)) { printf("cost %s: no layout after %.0f s\n", file, seconds() - t); return 20; }
    first_time = seconds() - t; /* the fonts are loaded */
    RemoveDTObject(w, first); DisposeDTObject(first);
    before = AvailMem(MEMF_ANY);
    t = seconds();
    if (!(o = show(w, file)) || !settle(w, o)) return 20;
    open_time = seconds() - t;
    before -= AvailMem(MEMF_ANY);
    total = get(o, DTA_TotalVert);
    range = total - 25; /* every step below goes to another position */
    t = seconds();
    for (i = 0; ENOUGH(i, 10, 4); ++i) {
        int width = w->Width + (i & 1 ? 100 : -100);
        resize(w, width);
        while (w->Width != width) { WaitPort(w->UserPort); messages(w, o); }
        while (info(o)->si_Flags & (DTSIF_LAYOUT | DTSIF_LAYOUTPROC)) { Delay(1); messages(w, o); }
    }
    resize_time = (seconds() - t) / i;
    settle(w, o);
    t = seconds();
    for (i = 0; ENOUGH(i, 100, 10); ++i) SetDTAttrs(o, w, NULL, DTA_TopVert, (long)(i + 1) * (range / 3 + 1) % range, TAG_DONE);
    scroll_time = (seconds() - t) / i;
    /* The same again untimed: each call drew before it returned, without any
     * message handled in between. */
    for (i = 0; i < LOOKS; ++i) {
        SetDTAttrs(o, w, NULL, DTA_TopVert, (long)(i + 1) * (range / 3 + 1) % range, TAG_DONE);
        now = window_pixels(w, o);
        drawn += now != last;
        last = now;
    }
    printf("cost %s rich=%d units=%d memory=%lu first_ms=%.0f open_ms=%.0f resize_ms=%.1f scroll_ms=%.2f drawn=%d\n", file, is_rich(o), total,
           (unsigned long)before, first_time * 1e3, open_time * 1e3, resize_time * 1e3, scroll_time * 1e3, drawn);
    RemoveDTObject(w, o); DisposeDTObject(o); CloseWindow(w);
    return 0;
}

static int look(const char *file, const char *name)
{
    static const int steps[] = { 1, 1, 2, 7, 1, -1, -2, 3, 15, -9, -1, 1, 40, -40, 5, 5, -1 };
    char part[64];
    struct Window *w = window(), *over;
    Object *o;
    int i, page, total, round, same = 0, all = 0;
    if (!w || !(o = show(w, file)) || !settle(w, o)) return 20;
    page = get(o, DTA_VisibleVert); total = get(o, DTA_TotalVert);
    printf("look %s rich=%d total=%d visible=%d htotal=%ld hvisible=%ld\n", name, is_rich(o), total, page,
           (long)get(o, DTA_TotalHoriz), (long)get(o, DTA_VisibleHoriz));
    for (i = 0; i < 6; ++i) {
        SetDTAttrs(o, w, NULL, DTA_TopVert, i * (page - 1), TAG_DONE);
        settle(w, o);
        snprintf(part, sizeof(part), "%s-%d", name, i);
        shot(part);
        if (i * (page - 1) + page >= total) break;
    }
    for (round = 0; round < 2; ++round) {
        int top = 0;
        SetDTAttrs(o, w, NULL, DTA_TopVert, 0, TAG_DONE);
        settle(w, o);
        for (i = 0; i < (int)(sizeof(steps) / sizeof(*steps)); ++i) {
            ULONG moved, drawn;
            over = round ? OpenWindowTags(NULL, WA_Left, w->LeftEdge + 100, WA_Top, w->TopEdge + 60, WA_Width, 200, WA_Height, 90, TAG_DONE) : NULL;
            top += steps[i];
            if (top + page > total) top = total - page;
            if (top < 0) top = 0;
            SetDTAttrs(o, w, NULL, DTA_TopVert, top, TAG_DONE);
            if (over) CloseWindow(over);
            Delay(3);
            if (round) { /* what came to light is asked for */
                struct IntuiMessage *m;
                while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
                    ULONG class = m->Class;
                    ReplyMsg((struct Message *)m);
                    if (class == IDCMP_REFRESHWINDOW) { BeginRefresh(w); EndRefresh(w, TRUE); }
                }
            }
            moved = window_pixels(w, o);
            RefreshDTObjects(o, w, NULL, TAG_DONE);
            settle(w, o);
            drawn = window_pixels(w, o);
            ++all; same += moved == drawn;
            if (moved != drawn) printf("look %s round=%d step=%d differs\n", name, round, i);
        }
    }
    printf("look %s scrolled=%d same=%d\n", name, all, same);
    {   /* X1 Y1 X2 Y2, in the view; the last two with the view scrolled */
        static const WORD drags[][5] = { { 30, 20, 300, 60, 0 }, { 400, 300, 40, 30, 0 }, { 100, 100, 104, 101, 0 }, { 60, 200, 60, 200, 0 },
                                         { 30, 60, 480, 330, 7 }, { 500, 200, 20, 90, 19 } };
        struct IBox *d = (struct IBox *)get(o, DTA_Domain);
        int seen = 0;
        ULONG fresh;
        all = same = 0;
        ActivateWindow(w); Delay(10);
        for (i = 0; i < (int)(sizeof(drags) / sizeof(*drags)); ++i) {
            const WORD *m = drags[i];
            int dx = w->LeftEdge + d->Left, dy = w->TopEdge + d->Top;
            char input[512];
            ULONG before, moved;
            SetDTAttrs(o, w, NULL, DTA_TopVert, m[4], TAG_DONE); settle(w, o);
            before = window_pixels(w, o);
            snprintf(input, sizeof(input), "mousemove %d %d sleep 0.06 mousedown 1 sleep 0.06 mousemove %d %d sleep 0.06 mousemove %d %d sleep 0.06 "
                     "mousemove %d %d sleep 0.06 mouseup 1 sleep 0.06 mousemove 700 550", dx + m[0], dy + m[1], dx + (m[0] + m[2]) / 2, dy + (m[1] + m[3]) / 2,
                     dx + m[2], dy + m[3] + 9, dx + m[2], dy + m[3]);
            snprintf(part, sizeof(part), "%s-drag%d", name, i);
            host(part, input); Delay(15); settle(w, o);
            moved = window_pixels(w, o);
            RefreshDTObjects(o, w, NULL, TAG_DONE); settle(w, o);
            fresh = window_pixels(w, o);
            ++all; same += moved == fresh; seen += moved != before;
            if (i == 1 || i == 4) shot(part);
            Delay(60); /* not a double click */
        }
        printf("look %s dragged=%d same=%d seen=%d\n", name, all, same, seen);
    }
    RemoveDTObject(w, o); DisposeDTObject(o); CloseWindow(w);
    return 0;
}

static int loaded(const char *name)
{
    int found;
    Forbid();
    found = FindName(&SysBase->LibList, name) != NULL;
    Permit();
    return found;
}

static void flush(void)
{
    int i;
    for (i = 0; i < 10; ++i) {
        /* More than the system has: exec asks the libraries to leave. */
        IPTR size = AvailMem(MEMF_TOTAL);
        APTR block = AllocMem(size, MEMF_ANY);
        if (block) FreeMem(block, size);
        Delay(5);
    }
}

static int expunge(const char *name)
{
    int before = loaded(name), i, good = 0;
    char text[64];
    FILE *f;
    flush();
    for (i = 0; i < 100; ++i) {
        void *block = malloc(1000 + i);
        snprintf(text, sizeof(text), "%d %.2f %s", i, i / 4.0, name);
        if (!(f = fopen("SYS:out/expunge.tmp", "w"))) { free(block); continue; }
        fputs(text, f); fclose(f);
        if ((f = fopen("SYS:out/expunge.tmp", "r"))) {
            char back[64] = "";
            fgets(back, sizeof(back), f); fclose(f);
            good += block && !strcmp(back, text) && strtol(back, NULL, 10) == i;
        }
        free(block);
    }
    printf("expunge %s before=%d after=%d good=%d\n", name, before, loaded(name), good);
    return 0;
}

static int flushed(const char *file, const char *name)
{
    static struct MemoryFaults f;
    ULONG before = 0;
    LONG lost = 0;
    int round, used = 0, gone = 0;
    f.port.mp_Node.ln_Name = MEMORY_FAULTS_PORT; f.port.mp_Flags = PA_IGNORE;
    NewList(&f.port.mp_MsgList); AddPort(&f.port);
    for (round = 0; round < 6; ++round) {
        struct Window *w = window();
        Object *o;
        if (!w || !(o = show(w, file)) || !settle(w, o)) { RemPort(&f.port); return 20; }
        used += loaded(name);
        RemoveDTObject(w, o); DisposeDTObject(o); CloseWindow(w);
        flush();
        gone += !loaded(name);
        if (round == 1) before = AvailMem(MEMF_ANY);
        lost = before - AvailMem(MEMF_ANY);
    }
    RemPort(&f.port);
    printf("flush %s rounds=%d used=%d gone=%d lost=%ld blocks=%ld bytes=%ld\n", name, round, used, gone, (long)lost,
           (long)f.blocks, (long)f.bytes);
    return 0;
}

/* Whatever allocation is refused, a view on the window is right. */
static int richfaults(const char *file)
{
    static struct MemoryFaults f;
    struct Window *w;
    Object *o;
    ULONG good[2];
    int n, i, full, pass, views = 0, texts = 0, wrong = 0, hits = 0, stuck = 0, recovered;
    FILE *log = fopen("SYS:out/richfaults.log", "w");
    f.port.mp_Node.ln_Name = MEMORY_FAULTS_PORT; f.port.mp_Flags = PA_IGNORE;
    NewList(&f.port.mp_MsgList); AddPort(&f.port);
    if (!log || !(w = window()) || !(o = show(w, file)) || !settle(w, o) || !is_rich(o)) { RemPort(&f.port); return 20; }
    full = w->Width;
    good[0] = window_pixels(w, o);
    resize(w, full - 200); resized(w, o, full - 200);
    good[1] = window_pixels(w, o);
    /* First pass: the refusal finds no fonts, as the one before spoiled them.
     * Second pass: it finds a complete view. */
    for (pass = 0; pass < 2; ++pass)
    for (n = 1, i = 0; n < 200000; n += 1 + n / 14, i ^= 1) {
        int width = i ? full - 200 : full;
        if (pass) { resize(w, width - 50); if (!resized(w, o, width - 50) || !is_rich(o)) ++stuck; }
        f.hits = 0; f.countdown = n;
        resize(w, width);
        if (!resized(w, o, width)) ++stuck;
        f.countdown = 0;
        if (!f.hits) break;
        ++hits;
        if (!is_rich(o)) ++texts;
        else if (window_pixels(w, o) == good[i]) ++views;
        else {
            ULONG now = window_pixels(w, o);
            char name[32];
            ++wrong;
            snprintf(name, sizeof(name), "wrong-%d", n);
            shot(name);
            Delay(50); messages(w, o);
            fprintf(log, "wrong n=%d width=%d hits=%ld other=%d later rich=%d right=%d same=%d\n", n, width, (long)f.hits,
                    now == good[i ^ 1], is_rich(o), window_pixels(w, o) == good[i], window_pixels(w, o) == now);
        }
    }
    resize(w, full - 1); resized(w, o, full - 1);
    resize(w, full); resized(w, o, full);
    recovered = is_rich(o) && window_pixels(w, o) == good[0];
    fprintf(log, "faults hits=%d view=%d text=%d wrong=%d stuck=%d last=%d recovered=%d stack=%lu\n",
            hits, views, texts, wrong, stuck, n, recovered, (unsigned long)f.stack);
    fclose(log);
    RemoveDTObject(w, o); DisposeDTObject(o); CloseWindow(w);
    RemPort(&f.port);
    return 0;
}

/* A catalogue of fonts that fails for want of memory is not kept: the next
 * object reads it again and has every substitute. Each round loads the fonts
 * afresh (SYS:fonts under a new assign), opens a Latin document, which needs
 * no catalogue, then the document with other scripts with allocation n
 * refused, then again without. The module is loaded and flushed under the
 * count, so what it holds at the end is what the rounds lost. */
static int catfaults(void)
{
    static struct MemoryFaults f;
    struct Window *w;
    Object *o;
    ULONG good;
    int n, round = 0, hits = 0, recovered = 0, wrong = 0, repeated = 0, retried = 0, texts = 0, gone;
    char name[16], directory[20];
    FILE *log = fopen("SYS:out/catfaults.log", "w");
    flush();
    f.port.mp_Node.ln_Name = MEMORY_FAULTS_PORT; f.port.mp_Flags = PA_IGNORE;
    NewList(&f.port.mp_MsgList); AddPort(&f.port);
    if (!log || !(w = window())) { RemPort(&f.port); return 20; }
    SetVar("MarkdownFonts", "SYS:fonts", -1, GVF_GLOBAL_ONLY);
    if (!(o = show(w, "SYS:rich.mdfault")) || !settle(w, o) || !is_rich(o)) { RemPort(&f.port); return 20; }
    good = window_pixels(w, o);
    drop(w, o);
    for (n = 1; n < 100000; n += 1 + n / 14) {
        int tries, before;
        BPTR lock = Lock("SYS:fonts", SHARED_LOCK);
        snprintf(name, sizeof(name), "CAT%d", ++round);
        snprintf(directory, sizeof(directory), "%s:", name);
        if (!lock || !AssignLock(name, lock)) { if (lock) UnLock(lock); break; }
        SetVar("MarkdownFonts", directory, -1, GVF_GLOBAL_ONLY);
        if ((o = show(w, "SYS:latin.mdfault"))) { settle(w, o); drop(w, o); }
        before = f.catalogues; f.hits = 0; f.countdown = n;
        if ((o = show(w, "SYS:rich.mdfault"))) settle(w, o);
        f.countdown = 0;
        tries = f.catalogues - before;
        if (o && !is_rich(o)) ++texts;
        drop(w, o);
        if (f.hits) {
            ++hits;
            if (tries > 1) ++repeated;
            before = f.catalogues;
            if ((o = show(w, "SYS:rich.mdfault")) && settle(w, o) && is_rich(o) && window_pixels(w, o) == good) ++recovered;
            else {
                char shotname[32];
                if (++wrong <= 2) { snprintf(shotname, sizeof(shotname), "catfault-%d", n); shot(shotname); }
                fprintf(log, "not recovered n=%d object=%d rich=%d tries=%ld\n", n, o != NULL, o ? is_rich(o) : -1,
                        (long)(f.catalogues - before));
            }
            retried += f.catalogues - before;
            drop(w, o);
        }
        SetVar("MarkdownFonts", "SYS:fonts", -1, GVF_GLOBAL_ONLY); /* the round's set is let go */
        if ((o = show(w, "SYS:latin.mdfault"))) { settle(w, o); drop(w, o); }
        AssignLock(name, 0);
        if (!f.hits) break;
    }
    DeleteVar("MarkdownFonts", GVF_GLOBAL_ONLY);
    CloseWindow(w);
    flush();
    gone = !loaded("mdfault.datatype");
    fprintf(log, "catfaults rounds=%d hits=%d text=%d recovered=%d wrong=%d repeated=%d retried=%d gone=%d blocks=%ld bytes=%ld last=%d\n",
            round, hits, texts, recovered, wrong, repeated, retried, gone, (long)f.blocks, (long)f.bytes, n);
    fclose(log);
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

/* Its title may be an answer to the user, so the window itself. */
static int is_open(struct Window *wanted)
{
    struct Screen *s = LockPubScreen(NULL);
    struct Window *w = NULL;
    ULONG lock = LockIBase(0);
    if (s) for (w = s->FirstWindow; w && w != wanted; w = w->NextWindow) {}
    UnlockIBase(lock);
    if (s) UnlockPubScreen(NULL, s);
    return w != NULL;
}

/* ---- pictures ---- */

/* Where the pure colours of the test pictures are in the view: how many pixels,
 * and the box round them. */
struct Patch { int count, x1, y1, x2, y2; };
enum { RED, GREEN, BLUE, MAGENTA, PATCHES };

static int patches(struct Window *w, Object *o, struct Patch *patch)
{
    static const UBYTE pure[PATCHES][3] = { { 255, 0, 0 }, { 0, 255, 0 }, { 0, 0, 255 }, { 255, 0, 255 } };
    struct IBox d = on_screen(w, o);
    UBYTE *p = AllocVec(d.Width * d.Height * 3, MEMF_ANY), *q = p;
    int x, y, k;
    for (k = 0; k < PATCHES; ++k) patch[k] = (struct Patch){ 0, 9999, 9999, -1, -1 };
    if (!p) return 0;
    ReadPixelArray(p, 0, 0, d.Width * 3, w->RPort, d.Left, d.Top, d.Width, d.Height, RECTFMT_RGB);
    for (y = 0; y < d.Height; ++y) for (x = 0; x < d.Width; ++x, q += 3)
        for (k = 0; k < PATCHES; ++k)
            if (abs(q[0] - pure[k][0]) + abs(q[1] - pure[k][1]) + abs(q[2] - pure[k][2]) < 48) {
                struct Patch *a = &patch[k];
                ++a->count;
                if (x < a->x1) a->x1 = x;
                if (x > a->x2) a->x2 = x;
                if (y < a->y1) a->y1 = y;
                if (y > a->y2) a->y2 = y;
            }
    FreeVec(p);
    return 1;
}

static void picture_state(FILE *log, struct Window *w, Object *o, const char *part, const char *name, struct Patch *patch)
{
    struct IBox *d = (struct IBox *)get(o, DTA_Domain);
    char file[64];
    int k, quiet = settle(w, o);
    patches(w, o, patch);
    fprintf(log, "%s-%s\t%d\t%d\t%d\t%ld\t%08lx", name, part, quiet, is_rich(o), d->Width, (long)get(o, DTA_TopVert), (unsigned long)window_pixels(w, o));
    for (k = 0; k < PATCHES; ++k) {
        struct Patch *a = &patch[k];
        fprintf(log, "\t%d:%dx%d", a->count, a->count ? a->x2 - a->x1 + 1 : 0, a->count ? a->y2 - a->y1 + 1 : 0);
    }
    fputc('\n', log); fflush(log);
    snprintf(file, sizeof(file), "%s-%s", name, part);
    shot(file);
}

/* Pictures are loaded while the document is shown already. */
static void await(struct Window *w, Object *o, int colour, struct Patch *patch)
{
    int i;
    for (i = 0; i < PATIENCE; i += 10) {
        settle(w, o);
        if (!patches(w, o, patch) || patch[colour].count) return;
    }
}

static int depicted(const char *file, const char *name)
{
    struct Window *w = window();
    FILE *log = fopen("SYS:out/pictures.txt", "a");
    struct Patch at[PATCHES];
    char input[256];
    Object *o;
    int full;
    if (!w || !log || !(o = show(w, file))) return 20;
    full = w->Width;
    ActivateWindow(w);
    host("focus", "search --onlyvisible --name AROS windowfocus mousemove 700 550");
    await(w, o, GREEN, at); picture_state(log, w, o, "open", name, at);
    resize(w, full - 200); resized(w, o, full - 200); picture_state(log, w, o, "narrow", name, at);
    resize(w, full); resized(w, o, full); picture_state(log, w, o, "again", name, at);
    snprintf(input, sizeof(input), "mousemove %d %d sleep 0.06 mousedown 1 sleep 0.06 mouseup 1 sleep 0.06 mousemove 700 550",
             on_screen(w, o).Left + w->LeftEdge + (at[BLUE].x1 + at[BLUE].x2) / 2, on_screen(w, o).Top + w->TopEdge + (at[BLUE].y1 + at[BLUE].y2) / 2);
    host("click", input); Delay(25); picture_state(log, w, o, "link", name, at);
    trigger(w, o, STM_RETRACE, 1); picture_state(log, w, o, "back", name, at);
    /* to another document with a picture, and back */
    trigger(w, o, STM_NEXT_FIELD, 2);
    trigger(w, o, STM_ACTIVATE_FIELD, 1);
    { int i; for (i = 0; i < 100 && at[GREEN].count; ++i) { Delay(2); settle(w, o); patches(w, o, at); } }
    await(w, o, RED, at); picture_state(log, w, o, "other", name, at);
    trigger(w, o, STM_RETRACE, 1);
    await(w, o, GREEN, at); picture_state(log, w, o, "home", name, at);
    RemoveDTObject(w, o); DisposeDTObject(o); CloseWindow(w);
    fclose(log);
    return 0;
}

/* An own screen for the windows of the others, where the desktop has fewer
 * than 15 bits, as on the chipset of an Amiga. It stays until Ctrl-C. */
static int screen(int depth)
{
    /* Up to 16 colours: the chips of the Amiga, planes and all. */
    int chips = depth <= 4;
    ULONG mode = chips ? HIRESLACE_KEY : BestCModeIDTags(CYBRBIDTG_Depth, depth, CYBRBIDTG_NominalWidth, 800, CYBRBIDTG_NominalHeight, 600, TAG_DONE);
    struct Screen *s = mode == (ULONG)INVALID_ID ? NULL : OpenScreenTags(NULL, SA_DisplayID, mode, SA_Depth, depth,
        SA_Width, chips ? 640 : 800, SA_Height, chips ? 400 : 600, SA_PubName, (IPTR)"DTVIEW", SA_Title, (IPTR)"dtview", SA_SharePens, TRUE, TAG_DONE);
    printf("mode=%08lx", (unsigned long)mode);
    if (!s) { printf(" no screen\n"); return 20; }
    printf(" screen=%dx%d bits=%ld\n", s->Width, s->Height, (long)GetBitMapAttr(s->RastPort.BitMap, BMA_DEPTH));
    fflush(stdout);
    PubScreenStatus(s, 0);
    SetDefaultPubScreen("DTVIEW");
    Wait(SIGBREAKF_CTRL_C);
    SetDefaultPubScreen(NULL);
    while (!CloseScreen(s)) Delay(10);
    return 0;
}

/* ---- links to the web and to mail ---- */

struct Library *OpenURLBase;

static int gotlink(const char *address)
{
    FILE *f = fopen("SYS:out/addresses.txt", "a");
    if (!f) return 20;
    fprintf(f, "%s\n", address);
    fclose(f);
    return 0;
}

static int addresses(void)
{
    FILE *f = fopen("SYS:out/addresses.txt", "r");
    int c, n = 0;
    if (!f) return 0;
    while ((c = fgetc(f)) != EOF) n += c == '\n';
    fclose(f);
    return n;
}

static int link_programs(void)
{
    static struct URL_BrowserNode browser;
    static struct URL_MailerNode mailer;
    struct TagItem defaults[] = { { URL_GetPrefs_Mode, URL_GetPrefs_Mode_Default }, { TAG_DONE, 0 } }, none[] = { { TAG_DONE, 0 } };
    struct URL_Prefs *p;
    int ok;
    if (!(OpenURLBase = OpenLibrary("openurl.library", 0)) || !(p = URL_GetPrefsA(defaults))) return 0;
    strcpy(browser.ubn_Name, "Test"); strcpy(browser.ubn_Path, "SYS:C/dtview gotlink \"%u\"");
    strcpy(mailer.umn_Name, "Test"); strcpy(mailer.umn_Path, "SYS:C/dtview gotlink \"mail %a, %s\"");
    /* Not freed: the nodes are ours, and the library keeps a copy. */
    NewList((struct List *)&p->up_BrowserList); NewList((struct List *)&p->up_MailerList);
    AddTail((struct List *)&p->up_BrowserList, (struct Node *)&browser);
    AddTail((struct List *)&p->up_MailerList, (struct Node *)&mailer);
    p->up_DefLaunch = TRUE;
    ok = URL_SetPrefsA(p, none);
    CloseLibrary(OpenURLBase);
    return ok;
}

/* A click on the first gadget with an identity: the button of the requester. */
static int answer(const char *name)
{
    struct Window *w = NULL;
    struct Gadget *g;
    char input[128];
    int i, x = 0, y = 0;
    for (i = 0; i < 250 && !w; ++i) {
        struct Screen *s = LockPubScreen(NULL);
        ULONG lock = LockIBase(0);
        for (w = s->FirstWindow; w && !(w->Title && !strcmp((char *)w->Title, "markdown.datatype")); w = w->NextWindow) ;
        if (w)
            for (g = w->FirstGadget; g; g = g->NextGadget)
                if (!(g->GadgetType & GTYP_SYSGADGET)) { x = w->LeftEdge + g->LeftEdge + g->Width / 2; y = w->TopEdge + g->TopEdge + g->Height / 2; }
        UnlockIBase(lock);
        UnlockPubScreen(NULL, s);
        if (!w) Delay(2);
    }
    if (!w) return 0;
    Delay(20); shot(name);
    snprintf(input, sizeof(input), "mousemove %d %d sleep 0.1 mousedown 1 sleep 0.1 mouseup 1", x, y);
    host("answer", input);
    return 1;
}

static int weblinks(const char *file, const char *name, int open)
{
    struct Window *w = window();
    struct IBox *d;
    ULONG before, top;
    char part[64], input[160];
    Object *o;
    int i, told, was, start = addresses();
    if (!w || (open && !link_programs()) || !(o = show(w, file)) || !settle(w, o)) return 20;
    ActivateWindow(w); Delay(10);
    host("weblinks-focus", "search --onlyvisible --name AROS windowfocus mousemove 700 550");
    before = window_pixels(w, o); top = get(o, DTA_TopVert);
    printf("%s rich=%d opened=%d\n", name, is_rich(o), addresses());
    if (!open) {
        trigger(w, o, STM_NEXT_FIELD, 1); trigger(w, o, STM_ACTIVATE_FIELD, 1);
        snprintf(part, sizeof(part), "%s-missing", name);
        told = answer(part);
        Delay(100); messages(w, o);
        trigger(w, o, STM_PREV_FIELD, 0);
        printf("%s told=%d moved=%d rich=%d\n", name, told, (ULONG)get(o, DTA_TopVert) != top, is_rich(o));
    } else {
        for (i = 0; i < 8; ++i) { /* twice at once, as a key that repeats */
            trigger(w, o, STM_NEXT_FIELD, 1); trigger(w, o, STM_ACTIVATE_FIELD, 2);
            Delay(110); messages(w, o);
        }
        was = addresses();
        SetDTAttrs(o, w, NULL, DTA_TopVert, 0, TAG_DONE); settle(w, o);
        d = (struct IBox *)get(o, DTA_Domain);
        snprintf(input, sizeof(input), "mousemove %d %d sleep 0.06 mousedown 1 sleep 0.06 mouseup 1 mousemove 700 550",
                 w->LeftEdge + d->Left + 30, w->TopEdge + d->Top + (is_rich(o) ? 16 : 4));
        host("weblinks-click", input);
        Delay(110); messages(w, o);
        printf("%s keys=%d click=%d same=%d\n", name, was - start, addresses() - was, window_pixels(w, o) == before);
    }
    RemoveDTObject(w, o); DisposeDTObject(o); CloseWindow(w);
    return 0;
}

/* ---- what the window title answers, in MultiView ---- */

static void title_of(struct Window *w, char *out, size_t size)
{
    ULONG lock = LockIBase(0);
    snprintf(out, size, "%s", w->Title ? (char *)w->Title : "");
    UnlockIBase(lock);
}

/* The title after this input, once it is the same for a while. */
static void answered(struct Window *w, const char *name, const char *part, const char *input, int picture)
{
    char now[160], last[160] = "", file[64];
    int i, same = 0;
    snprintf(file, sizeof(file), "%s-%s", name, part);
    if (*input) host("answers", input);
    for (i = 0; i < 100 && same < 12; ++i) {
        Delay(3); title_of(w, now, sizeof(now));
        same = strcmp(now, last) ? 0 : same + 1;
        strcpy(last, now);
    }
    printf("%s\t%s\t%08lx\n", file, last, (unsigned long)quiet_pixels(w));
    fflush(stdout);
    if (picture) shot(file);
}

static int answers(const char *title, const char *name, int text)
{
    struct Window *w = window_of(title);
    char input[160];
    int x, y, i;
    static const char *const refused[] = { "missing", "script", "file" };
    if (!w) return 20;
    ActivateWindow(w); Delay(10);
    answered(w, name, "start", "search --onlyvisible --name AROS windowfocus mousemove 700 550", 1);
    x = w->LeftEdge + w->BorderLeft + 30; y = w->TopEdge + w->BorderTop + (text ? 4 : 16);
    if (!text) { /* over a target the class hears of the pointer once the object is active */
        snprintf(input, sizeof(input), "mousemove %d %d sleep 0.06 mousedown 1 sleep 0.06 mouseup 1", x + 350, y);
        answered(w, name, "active", input, 0);
        snprintf(input, sizeof(input), "mousemove %d %d", x, y); answered(w, name, "over", input, 1);
        snprintf(input, sizeof(input), "mousemove %d %d", x + 350, y); answered(w, name, "off", input, 0);
    }
    snprintf(input, sizeof(input), "mousemove %d %d sleep 0.06 mousedown 1", x, y); answered(w, name, "pressed", input, 1);
    snprintf(input, sizeof(input), "mousemove %d %d sleep 0.06 mouseup 1 sleep 0.06 mousemove 700 550", x + 350, y);
    answered(w, name, "dragged", input, 0);
    answered(w, name, "tab", "key Tab", 0);
    for (i = 0; i < 3; ++i) answered(w, name, refused[i], "key Tab Return", 1);
    answered(w, name, "inside", "key Tab Return", 0);
    answered(w, name, "back", "key BackSpace", 0);
    if (!text) {
        answered(w, name, "code", "key Tab", 0);
        answered(w, name, "copied", "key Return", 1);
        if (Execute("Assign CLIPS: SYS:noclips", 0, 0)) answered(w, name, "refused", "key Return", 1);
        Execute("Assign CLIPS: SYS:out/clips", 0, 0);
    }
    answered(w, name, "all", "key Super_R+c", 0);
    answered(w, name, "next", "key Tab", 0);
    return 0;
}

/* ---- search, in MultiView ---- */

/* As if the user chose an item of the last menu that begins so. MultiView
 * gives none of them a key. */
static int choose(struct Window *w, const char *text)
{
    struct Menu *menu = w->MenuStrip;
    struct MenuItem *item;
    struct MsgPort *port;
    struct IntuiMessage *m;
    int number = 0, i = 0;
    if (!menu) return 0;
    for (; menu->NextMenu; menu = menu->NextMenu) ++number;
    for (item = menu->FirstItem; item; item = item->NextItem, ++i)
        if ((item->Flags & ITEMTEXT) && !strcmp((char *)((struct IntuiText *)item->ItemFill)->IText, text)) break;
    if (!item || !(item->Flags & ITEMENABLED) || !(port = CreateMsgPort()) || !(m = calloc(1, sizeof(*m)))) return 0;
    item->NextSelect = MENUNULL;
    m->ExecMessage.mn_ReplyPort = port; m->ExecMessage.mn_Length = sizeof(*m);
    m->Class = IDCMP_MENUPICK; m->Code = FULLMENUNUM(number, i, NOSUB); m->IDCMPWindow = w;
    PutMsg(w->UserPort, &m->ExecMessage);
    WaitPort(port); GetMsg(port);
    DeleteMsgPort(port); free(m);
    return 1;
}

static struct Window *asked(int wanted)
{
    struct Window *w = NULL;
    int i;
    for (i = 0; i < 200 && ((w = window_of("Search")) != NULL) != wanted; ++i) Delay(2);
    Delay(10);
    return w;
}

static int finds(const char *title, const char *name)
{
    struct Window *w = window_of(title);
    char text[64];
    LONG n;
    int i, ok;
    static const struct { const char *part, *menu, *input; } step[] = {
        { "first", "Search for...", "key n e e d l e Return" }, { "next", "Search for next", "" }, { "round", "Search for next", "" },
        { "back", "Search for previous", "" }, { "none", "Search for...", "key n Return" }, { "given-up", "Search for...", "key Escape" }
    };
    if (!w) return 20;
    ActivateWindow(w); Delay(10);
    answered(w, name, "start", "search --onlyvisible --name AROS windowfocus mousemove 700 550", 0);
    for (i = 0; i < 6; ++i) {
        ok = choose(w, step[i].menu);
        if (*step[i].input) {
            ok &= asked(1) != NULL;
            if (!i) { snprintf(text, sizeof(text), "%s-ask", name); shot(text); }
            host("finds", step[i].input);
            ok &= asked(0) == NULL;
        }
        answered(w, name, step[i].part, "", i < 2);
        clip_put("none", 4);
        ActivateWindow(w); Delay(5);
        host("finds", "key Super_R+c"); Delay(50);
        n = clip_get_chunk(MAKE_ID('U','T','F','8'), text, sizeof(text) - 1);
        printf("%s-%s-copy\t%d %.*s\t%s\n", name, step[i].part, ok, n < 20 ? n < 0 ? 0 : (int)n : 20, text, n == 57 ? "all" : "");
    }
    /* The window that asks must go when the document does. */
    ok = choose(w, "Search for...") && asked(1);
    ActivateWindow(w); Delay(10);
    host("finds", "key Escape");
    ok &= asked(0) == NULL && !window_of(title);
    printf("%s-closed\t%d\t\n", name, ok);
    return 0;
}

/* ---- links to other documents, in MultiView ---- */

/* NAME=KEYS ...: what the title says and how it looks after each. */
static int moves(const char *title, const char *name, int count, char **steps)
{
    struct Window *w = window_of(title);
    char part[32], keys[80], text[40];
    LONG n;
    int i;
    if (!w) return 20;
    ActivateWindow(w); Delay(10);
    answered(w, name, "start", "search --onlyvisible --name AROS windowfocus mousemove 700 550", 1);
    for (i = 0; i < count; ++i) {
        char *input = strchr(steps[i], '=');
        snprintf(part, sizeof(part), "%.*s", (int)(input - steps[i]), steps[i]);
        snprintf(keys, sizeof(keys), "key %s", input + 1);
        for (input = keys + 4; *input; ++input) if (*input == ',') *input = ' ';
        answered(w, name, part, keys, 1);
    }
    clip_put("none", 4);
    host("moves", "key Super_R+c"); Delay(50);
    n = clip_get_chunk(MAKE_ID('U','T','F','8'), text, sizeof(text) - 1);
    for (i = 0; i < 39 && i < n && text[i] != '\n'; ++i) {}
    printf("%s-copy\t%.*s\t\n", name, i, text);
    host("moves", "key Escape");
    for (i = 0; i < 200 && is_open(w); ++i) Delay(2);
    printf("%s-closed\t%d\t\n", name, i < 200);
    return 0;
}

int main(int argc, char **argv)
{
    int rc = 20;
    if (argc < 3) return 20;
    if (!(DataTypesBase = OpenLibrary("datatypes.library", 39))) return 20;
    if (!(CyberGfxBase = OpenLibrary("cybergraphics.library", 0))) return 20;
    if (!strcmp(argv[1], "look") && (argc == 4 || argc == 6)) {
        struct TextAttr look_font;
        if (argc == 6) {
            look_font.ta_Name = argv[4]; look_font.ta_YSize = atoi(argv[5]);
            look_font.ta_Style = FS_NORMAL; look_font.ta_Flags = 0;
            wanted_font = &look_font;
        }
        rc = look(argv[2], argv[3]);
    } else if (!strcmp(argv[1], "view") && (argc == 4 || argc == 6)) {
        static struct TextAttr font;
        if (argc == 6) { font.ta_Name = argv[4]; font.ta_YSize = atoi(argv[5]); wanted_font = &font; }
        rc = view(argv[2], argv[3]);
    } else if (!strcmp(argv[1], "mouse") && argc == 5) rc = mouse(argv[2], argv[3], argv[4]);
    else if (!strcmp(argv[1], "print") && argc == 4) rc = print(argv[2], argv[3]);
    else if (!strcmp(argv[1], "copy") && argc == 4) rc = copy(argv[2], argv[3]);
    else if (!strcmp(argv[1], "clip")) rc = clip(argv[2]);
    else if (!strcmp(argv[1], "faults")) rc = faults(argv[2]);
    else if (!strcmp(argv[1], "stress") && argc == 4) rc = stress(argv[2], atoi(argv[3]));
    else if (!strcmp(argv[1], "shot")) rc = shot(argv[2]) ? 0 : 10;
    else if (!strcmp(argv[1], "window")) rc = wait_window(argv[2]);
    else if (!strcmp(argv[1], "keys") && argc == 4) rc = keys(argv[2], argv[3]);
    else if (!strcmp(argv[1], "weblinks") && argc == 5) rc = weblinks(argv[2], argv[3], !strcmp(argv[4], "open"));
    else if (!strcmp(argv[1], "answers") && argc == 4) rc = answers(argv[2], argv[3], !strcmp(argv[3], "text"));
    else if (!strcmp(argv[1], "moves") && argc > 4) rc = moves(argv[2], argv[3], argc - 4, argv + 4);
    else if (!strcmp(argv[1], "depicted") && argc == 4) rc = depicted(argv[2], argv[3]);
    else if (!strcmp(argv[1], "finds") && argc == 4) rc = finds(argv[2], argv[3]);
    else if (!strcmp(argv[1], "gotlink")) rc = gotlink(argv[2]);
    else if (!strcmp(argv[1], "links")) rc = links(argv[2]);
    else if (!strcmp(argv[1], "linkkeys") && argc == 4) rc = linkkeys(argv[2], argv[3]);
    else if (!strcmp(argv[1], "rich") && argc == 4) rc = rich(argv[2], argv[3]);
    else if (!strcmp(argv[1], "cost")) rc = cost(argv[2]);
    else if (!strcmp(argv[1], "screen")) rc = screen(atoi(argv[2]));
    else if (!strcmp(argv[1], "fonts")) rc = fonts(argv[2]);
    else if (!strcmp(argv[1], "perf")) rc = perf();
    else if (!strcmp(argv[1], "expunge")) rc = expunge(argv[2]);
    else if (!strcmp(argv[1], "flush") && argc == 4) rc = flushed(argv[2], argv[3]);
    else if (!strcmp(argv[1], "several")) rc = several(argc - 2, argv + 2);
    else if (!strcmp(argv[1], "richfaults")) rc = richfaults(argv[2]);
    else if (!strcmp(argv[1], "catfaults")) rc = catfaults();
    CloseLibrary(CyberGfxBase);
    CloseLibrary(DataTypesBase);
    return rc;
}
