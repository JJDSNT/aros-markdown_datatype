/* AROS guest test for markdown.datatype in a real window.
 *   dtview view FILE NAME    open, resize, scroll, copy, save, dispose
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
#include <exec/memory.h>
#include <intuition/icclass.h>
#include <intuition/intuitionbase.h>
#include <intuition/gadgetclass.h>
#include <datatypes/datatypes.h>
#include <datatypes/datatypesclass.h>
#include <datatypes/textclass.h>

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

static int shot(const char *name)
{
    char path[128];
    int i;
    FILE *f;
    BPTR lock;
    snprintf(path, sizeof(path), "SYS:out/%s.req", name);
    if (!(f = fopen(path, "w"))) return 0;
    fclose(f);
    snprintf(path, sizeof(path), "SYS:out/%s.ok", name);
    for (i = 0; i < 200; ++i) {
        if ((lock = Lock(path, SHARED_LOCK))) { UnLock(lock); return 1; }
        Delay(5);
    }
    return 0;
}

static int dump(Object *o, const char *name, const char *part, FILE *log)
{
    char path[128];
    struct List *list = (struct List *)get(o, TDTA_LineList);
    struct TextFont *font = (struct TextFont *)get(o, DTA_TextFont);
    struct IBox *domain = (struct IBox *)get(o, DTA_Domain);
    struct Line *line;
    ULONG at = 0, rows = 0;
    FILE *f;
    snprintf(path, sizeof(path), "SYS:out/%s-%s.txt", name, part);
    if (!(f = fopen(path, "w"))) return 0;
    ObtainSemaphoreShared(&info(o)->si_Lock);
    ForeachNode(list, line) {
        int style = ((line->ln_Style & FSF_BOLD) ? 1 : 0) | ((line->ln_Style & FSF_ITALIC) ? 2 : 0) |
                    ((line->ln_Style & FSF_UNDERLINED) ? 4 : 0) | (line->ln_FgPen == 3 ? 8 : 0);
        for (; at < line->ln_XOffset; at += font->tf_XSize) fputc(' ', f);
        if (style) fprintf(f, "{%d:", style);
        fwrite(line->ln_Text, 1, line->ln_TextLen, f);
        if (style) fputc('}', f);
        at = line->ln_XOffset + line->ln_Width;
        if (line->ln_Flags & LNF_LF) { fputc('\n', f); at = 0; ++rows; }
    }
    ReleaseSemaphore(&info(o)->si_Lock);
    fclose(f);
    fprintf(log, "%s width=%d digit=%d proportional=%d rows=%lu total=%ld visible=%ld top=%ld\n", part,
            (int)domain->Width, (int)font->tf_XSize, !!(font->tf_Flags & FPF_PROPORTIONAL), (unsigned long)rows,
            (long)get(o, DTA_TotalVert), (long)get(o, DTA_VisibleVert), (long)get(o, DTA_TopVert));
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

static Object *show(struct Window *w, const char *file)
{
    Object *o = NewDTObject((APTR)file, ICA_TARGET, ICTARGET_IDCMP, GA_ID, 1, TAG_DONE);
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
    ok = settle(w, o) && dump(o, name, "wide", log);
    snprintf(path, sizeof(path), "%s-wide", name);
    ok = shot(path) && ok;

    SetDTAttrs(o, w, NULL, DTA_TopVert, 5, TAG_DONE);
    ok = settle(w, o) && dump(o, name, "scrolled", log) && ok;
    snprintf(path, sizeof(path), "%s-scrolled", name);
    ok = shot(path) && ok;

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
    if (!strcmp(argv[1], "view") && argc == 4) rc = view(argv[2], argv[3]);
    else if (!strcmp(argv[1], "stress") && argc == 4) rc = stress(argv[2], atoi(argv[3]));
    else if (!strcmp(argv[1], "shot")) rc = shot(argv[2]) ? 0 : 10;
    else if (!strcmp(argv[1], "window")) rc = wait_window(argv[2]);
    CloseLibrary(DataTypesBase);
    return rc;
}
