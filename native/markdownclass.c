/* markdown.datatype: read-only Markdown for DataTypes clients.
 *
 * A subclass of text.datatype. The superclass loads the file; this class
 * parses the source once and shows it through view.c. The superclass's line
 * list is made when it is needed: to print, and to show the document when
 * there is no view (no usable font, not enough memory, a screen with few
 * colours). Its text is ISO-8859-1; what is copied or saved comes from the
 * document itself. */
#include <stdlib.h>
#include <string.h>

#include <exec/types.h>
#include <exec/memory.h>
#include <graphics/rpattr.h>
#include <graphics/text.h>
#include <intuition/gadgetclass.h>
#include <intuition/cghooks.h>
#include <datatypes/datatypes.h>
#include <datatypes/datatypesclass.h>
#include <datatypes/textclass.h>
#include <devices/inputevent.h>
#include <devices/rawkeycodes.h>

#include <clib/alib_protos.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/layers.h>
#include <proto/utility.h>
#include <proto/datatypes.h>
#include <proto/keymap.h>

#include <aros/atomic.h>
#include <aros/symbolsets.h>

#include "markdown_intern.h"
#include "clip.h"
#include "link.h"
#include "search.h"
#include "amdt_selection.h"
#include "amdt_action.h"

ADD2LIBS("datatypes/text.datatype", 0, struct Library *, TextBase)
ADD2LIBS("keymap.library", 0, struct Library *, KeymapBase)

#define G(o) ((struct Gadget *)(o))

/* iffparse.library counts in LONG, and the ISO-8859-1 form of a text can be
 * longer than the text. */
#define MAX_TEXT 0x3fffffffUL

static void Notify(Object *o, struct GadgetInfo *ginfo, struct TagItem *tags)
{
    struct opUpdate msg;

    msg.MethodID     = OM_NOTIFY;
    msg.opu_AttrList = tags;
    msg.opu_GInfo    = ginfo;
    msg.opu_Flags    = 0;
    DoMethodA(o, (Msg)&msg);
}

static void NotifyBusy(Object *o, struct GadgetInfo *ginfo, BOOL busy)
{
    struct TagItem tags[] =
    {
        { GA_ID,    G(o)->GadgetID },
        { DTA_Busy, busy           },
        { TAG_DONE, 0              }
    };
    Notify(o, ginfo, tags);
}

/* ---- the window title, where a DataType can tell the user something ---- */

static void        Unlock(Class *cl, Object *o, struct GadgetInfo *ginfo);
static const char *OpenRelative(Class *cl, Object *o, struct GadgetInfo *ginfo, const amdt_navigation *link);

struct BeepJob
{
    struct MarkdownData *data;
    struct Screen       *screen;
};

static void BeepProcess(const char *text, ULONG length)
{
    const struct BeepJob *job = (const struct BeepJob *)text;

    DisplayBeep(job->screen);
    job->data->beeping = FALSE;
}

/* Not in the method: that runs with Intuition's lock of the gadgets, and
 * DisplayBeep() asks for those of the layers first, as does SetWindowTitles() of
 * the application, which then both wait for ever. StopProcesses() waits for it. */
static void Beep(Class *cl, Object *o, struct GadgetInfo *ginfo)
{
    struct MarkdownData *data = INST_DATA(cl, o);
    struct BeepJob      *job;

    if (!ginfo || data->beeping || !(job = malloc(sizeof(*job))))
        return;
    job->data     = data;
    job->screen   = ginfo->gi_Screen;
    data->beeping = TRUE;
    if (!RunLater(BeepProcess, "Markdown beep", (char *)job, sizeof(*job)))
    {
        data->beeping = FALSE;
        free(job);
    }
}

static ULONG Append(char *line, ULONG n, const char *text)
{
    while (*text && n + 1 < TITLE_LENGTH)
        line[n++] = *text++;
    line[n] = 0;
    return n;
}

static ULONG AppendNumber(char *line, ULONG n, ULONG number)
{
    char  digits[12];
    ULONG i = sizeof(digits) - 1;

    digits[i] = 0;
    do
        digits[--i] = '0' + number % 10;
    while (number /= 10);
    return Append(line, n, digits + i);
}

/* The client takes DTA_Title for its window, as MultiView does, and keeps the
 * pointer: the text stays in the object. It can be written by input.device,
 * by the layout and by the process of a copy. */
static STRPTR SetTitle(struct MarkdownData *data, const char *line)
{
    Forbid();
    strcpy(data->title, line);
    Permit();
    return data->title;
}

/* The name of the document, and what of it is not seen as it should be. */
static STRPTR PlainTitle(Class *cl, Object *o)
{
    struct MarkdownData *data = INST_DATA(cl, o);
    char                 line[TITLE_LENGTH];
    STRPTR               name = NULL;
    ULONG                n;

    if (data->moved)
        name = data->path;
    else
        GetDTAttrs(o, DTA_ObjName, (IPTR)&name, TAG_DONE);
    if (!name || (!data->missing && !data->moved))
        return name;
    if (!data->missing)
    {
        line[Append(line, 0, strlen(name) < TITLE_LENGTH ? name : (STRPTR)FilePart(name))] = 0;
        return SetTitle(data, line);
    }
    n = Append(line, 0, FilePart(name));
    if (n > TITLE_LENGTH / 2)
        n = TITLE_LENGTH / 2;
    n = Append(line, n, ": ");
    n = AppendNumber(line, n, data->missing);
    Append(line, n, data->missing == 1 ? " character has no glyph" : " characters have no glyph");
    return SetTitle(data, line);
}

/* line NULL: the plain title. */
static void Say(Class *cl, Object *o, struct GadgetInfo *ginfo, const char *line)
{
    struct TagItem tags[] =
    {
        { GA_ID,     G(o)->GadgetID },
        { DTA_Title, (IPTR)(line ? SetTitle(INST_DATA(cl, o), line) : PlainTitle(cl, o)) },
        { TAG_DONE,  0              }
    };

    Notify(o, ginfo, tags);
}

/* Names the target that is pressed, under the pointer or in focus. `next`: the
 * user did something else, which ends a message. */
static void SayTarget(Class *cl, Object *o, struct GadgetInfo *ginfo, ULONG node, BOOL next)
{
    struct MarkdownData *data = INST_DATA(cl, o);
    char                 line[TITLE_LENGTH];

    if (node == data->told && !(next && data->message))
        return;
    data->told    = node;
    data->message = FALSE;
    Say(cl, o, ginfo, amdt_action_describe(data->doc, node, line, sizeof(line)) ? line : NULL);
}

/* ---- other documents ---- */

struct OpenJob
{
    Class           *cl;
    Object          *object;
    struct Window   *window;
    BOOL             returning;
    struct Document *document; /* NULL = failed */
    LONG             error;
    char             shown[TITLE_LENGTH / 2]; /* for the user, ISO-8859-1 */
    char             part[PATH_LENGTH];       /* "#heading", or "" */
    char             path[PATH_LENGTH], other[PATH_LENGTH]; /* with the letters in UTF-8, in ISO-8859-1 */
};

/* On its own process, as DOS must not be called on input.device, where a click
 * arrives. The object waits for its end in StopProcesses(). */
static void OpenProcess(const char *text, ULONG length)
{
    struct OpenJob      *job  = (struct OpenJob *)text;
    struct MarkdownData *data = INST_DATA(job->cl, job->object);
    struct dtTrigger     here;

    data->opener = FindTask(NULL);
    if (!data->leaving)
        job->document = LoadDocument(job->path, &job->error);
    if (!data->leaving && !job->document && job->error == ERROR_OBJECT_NOT_FOUND && job->other[0])
        job->document = LoadDocument(job->other, &job->error);
    if (!data->leaving)
    {
        memset(&here, 0, sizeof(here));
        here.MethodID = DTM_TRIGGER;
        data->arrived = job;
        DoDTMethodA(job->object, job->window, NULL, (Msg)&here);
        data->arrived = NULL;
    }
    FreeDocument(job->document);
    Forbid();
    data->opener  = NULL;
    data->opening = FALSE;
    Permit();
}

/* Takes the job; FALSE: it could not start. */
static BOOL StartOpening(Class *cl, Object *o, struct GadgetInfo *ginfo, struct OpenJob *job)
{
    struct MarkdownData *data = INST_DATA(cl, o);

    job->cl       = cl;
    job->object   = o;
    job->window   = ginfo->gi_Window;
    data->opening = TRUE;
    if (RunLater(OpenProcess, "Markdown document", (char *)job, sizeof(*job)))
    {
        NotifyBusy(o, ginfo, TRUE);
        return TRUE;
    }
    data->opening = FALSE;
    free(job);
    return FALSE;
}

/* One document at a time: another link waits for nobody, it is not followed. */
static BOOL Opening(struct MarkdownData *data)
{
    return data->opening || data->next;
}

/* Why the link cannot be followed, or NULL. The caller holds si_Lock. */
static const char *OpenRelative(Class *cl, Object *o, struct GadgetInfo *ginfo, const amdt_navigation *link)
{
    struct MarkdownData *data = INST_DATA(cl, o);
    struct OpenJob      *job;
    amdt_view            part, v = link->target;
    amdt_status          status;
    ULONG                n = 0;
    size_t               count;

    if (Opening(data))
        return NULL;
    if (!data->path[0])
        return "this document is not from a file";
    if (!ginfo || !ginfo->gi_Window || !(job = calloc(1, sizeof(*job))))
        return "memory is short";
    status = amdt_action_path(link, data->path, FALSE, job->path, PATH_LENGTH, &part);
    if (status == AMDT_OK && (amdt_action_path(link, data->path, TRUE, job->other, PATH_LENGTH, &part) != AMDT_OK ||
                              !strcmp(job->path, job->other)))
        job->other[0] = 0;
    if (status == AMDT_OK && part.length >= PATH_LENGTH)
        status = AMDT_LIMIT;
    if (status != AMDT_OK)
    {
        free(job);
        return status == AMDT_LIMIT ? "the name is too long" : "this is no name of a file here";
    }
    memcpy(job->part, part.data, part.length);
    while (v.length && n + 5 < sizeof(job->shown))
    {
        size_t used = amdt_text_unit(v.data, v.length, job->shown + n, &count);

        n        += count;
        v.data   += used;
        v.length -= used;
    }
    return StartOpening(cl, o, ginfo, job) ? NULL : "memory is short";
}

/* To the document before this one; FALSE: there is none. The caller holds
 * si_Lock. */
static BOOL GoBack(Class *cl, Object *o, struct GadgetInfo *ginfo)
{
    struct MarkdownData *data = INST_DATA(cl, o);
    struct OpenJob      *job;
    const char          *name;

    if (!data->visits)
        return FALSE;
    if (Opening(data) || !ginfo || !ginfo->gi_Window)
        return TRUE;
    if (!(job = calloc(1, sizeof(*job))))
    {
        Beep(cl, o, ginfo);
        return TRUE;
    }
    strcpy(job->path, data->visit[data->visits - 1]->path);
    name = (const char *)FilePart(job->path);
    strncpy(job->shown, name, sizeof(job->shown) - 1);
    job->returning = TRUE;
    if (!StartOpening(cl, o, ginfo, job))
        Beep(cl, o, ginfo);
    return TRUE;
}

/* What the process hands over: shown by the next layout, or the user is told. */
static void Arrive(Class *cl, Object *o, struct GadgetInfo *ginfo)
{
    struct MarkdownData  *data = INST_DATA(cl, o);
    struct DTSpecialInfo *si   = (struct DTSpecialInfo *)G(o)->SpecialInfo;
    struct OpenJob       *job  = data->arrived;
    char                  why[80] = "it is no Markdown document", line[TITLE_LENGTH];
    ULONG                 n;

    if (data->leaving)
        return;
    ObtainSemaphore(&si->si_Lock);
    if (job->document && ginfo)
    {
        struct gpLayout layout;
        amdt_view       part = { job->part, strlen(job->part) };

        data->next      = job->document;
        data->returning = job->returning;
        data->heading   = part.length ? amdt_action_heading(job->document->doc, part) : 0;
        job->document   = NULL;

        layout.MethodID    = GM_LAYOUT;
        layout.gpl_GInfo   = ginfo;
        layout.gpl_Initial = FALSE;
        DoAsyncLayout(o, &layout);
    }
    else
    {
        if (job->error && job->error < DTERROR_UNKNOWN_DATATYPE)
            Fault(job->error, NULL, why, sizeof(why) - 30);
        n = Append(line, 0, job->returning ? "Cannot go back, " : "Not followed, ");
        n = Append(line, n, why);
        n = Append(line, n, ": ");
        Append(line, n, job->shown);
        data->message = TRUE;
        NotifyBusy(o, ginfo, FALSE);
        Say(cl, o, ginfo, line);
        Beep(cl, o, ginfo);
    }
    Unlock(cl, o, ginfo);
}

/* ---- pictures ---- */

struct PictureJob
{
    Class           *cl;
    Object          *object;
    struct Window   *window;
    struct Pictures *pictures;
};

#define PICTURES_WAIT (3 * TICKS_PER_SECOND) /* between two layouts with more of them */

static LONG Ticks(void)
{
    struct DateStamp now;

    DateStamp(&now);
    return now.ds_Minute * 60 * TICKS_PER_SECOND + now.ds_Tick;
}

/* Loads them while the document can already be read. Each time that there is
 * something new for a while, and at the end, a layout takes it in. When the
 * object got another document, the pictures of the one that went are freed here. */
static void PicturesProcess(const char *text, ULONG length)
{
    struct PictureJob   *job  = (struct PictureJob *)text;
    struct MarkdownData *data = INST_DATA(job->cl, job->object);
    struct Pictures     *all  = job->pictures;
    ULONG                shown = PicturesReady(all);
    LONG                 since = Ticks();
    BOOL                 gone = FALSE;

    while (!data->leaving && !gone && PicturesLeft(all))
    {
        LoadPicture(all, &data->leaving);
        if (!data->leaving && PicturesReady(all) != shown && (!PicturesLeft(all) || Ticks() - since > PICTURES_WAIT || Ticks() < since))
        {
            struct gpLayout layout;

            layout.MethodID    = GM_LAYOUT;
            layout.gpl_GInfo   = NULL;
            layout.gpl_Initial = FALSE;
            if (data->pictures == all)
                DoDTMethodA(job->object, job->window, NULL, (Msg)&layout);
            shown = PicturesReady(all);
            since = Ticks();
        }
        gone = data->pictures != all;
    }
    Forbid();
    if ((gone = data->pictures != all))
        Permit();
    else
    {
        data->loading = FALSE;
        Permit();
    }
    if (gone)
        FreePictures(all);
    AROS_ATOMIC_DEC(data->loaders);
}

/* After a layout that made a view. The caller holds si_Lock. */
static void StartPictures(Class *cl, Object *o, struct GadgetInfo *ginfo)
{
    struct MarkdownData *data = INST_DATA(cl, o);
    struct PictureJob   *job;

    if (!ginfo || !ginfo->gi_Window || data->leaving || data->loading)
        return;
    if (!data->looked)
    {
        data->looked   = TRUE;
        data->pictures = NewPictures(data->doc, data->path, ginfo->gi_Screen->Width);
    }
    if (!data->pictures || !PicturesLeft(data->pictures) || !(job = calloc(1, sizeof(*job))))
        return;
    job->cl       = cl;
    job->object   = o;
    job->window   = ginfo->gi_Window;
    job->pictures = data->pictures;
    data->loading = TRUE;
    AROS_ATOMIC_INC(data->loaders);
    if (!RunLater(PicturesProcess, "Markdown pictures", (char *)job, sizeof(*job)))
    {
        AROS_ATOMIC_DEC(data->loaders);
        data->loading = FALSE;
        free(job);
    }
}

/* The view that shows them is gone. The caller holds si_Lock. */
static void DropPictures(struct MarkdownData *data)
{
    struct Pictures *all = data->pictures;
    BOOL             loading;

    Forbid();
    loading        = data->loading;
    data->loading  = FALSE;
    data->pictures = NULL;
    Permit();
    data->looked   = FALSE;
    data->depicted = NULL;
    if (!loading) /* else its process sees that they went */
        FreePictures(all);
}

/* A followed link that leads out of the document, or nowhere: opened, or the
 * user is told why not. FALSE: nothing was said. */
static BOOL Leave(Class *cl, Object *o, struct GadgetInfo *ginfo, const amdt_navigation *link)
{
    struct MarkdownData *data = INST_DATA(cl, o);
    const char          *why  = amdt_action_refusal(link);
    char                 line[TITLE_LENGTH];
    ULONG                n;
    size_t               count;
    amdt_view            v = link->target;

    if (!why && link->kind == AMDT_NAV_RELATIVE)
    {
        if (!(why = OpenRelative(cl, o, ginfo, link)))
            return TRUE;
    }
    else if (!why && (link->kind != AMDT_NAV_EXTERNAL || OpenLink(link)))
        return FALSE;
    n = Append(line, 0, "Not followed, ");
    n = Append(line, n, why ? why : "memory is short");
    n = Append(line, n, ": ");
    while (v.length && n + 5 < TITLE_LENGTH)
    {
        size_t used = amdt_text_unit(v.data, v.length, line + n, &count);

        v.data   += used;
        v.length -= used;
        n        += count;
    }
    line[n] = 0;
    data->message = TRUE;
    Say(cl, o, ginfo, line);
    Beep(cl, o, ginfo);
    return TRUE;
}

/* A ClipDone. */
static void SayCopied(Class *cl, Object *o, struct GadgetInfo *ginfo, BOOL done, ULONG characters)
{
    struct MarkdownData *data = INST_DATA(cl, o);
    char                 line[TITLE_LENGTH];
    ULONG                n;

    if (done)
    {
        n = AppendNumber(line, Append(line, 0, "Copied "), characters);
        Append(line, n, characters == 1 ? " character" : " characters");
    }
    else
        Append(line, 0, "Not copied, the clipboard did not take it");
    data->message = TRUE;
    Say(cl, o, ginfo, line);
    if (!done)
        Beep(cl, o, ginfo);
}

static int Cancelled(void *unused)
{
    /* Not cleared here: the layout process clears it before a restart. */
    return (SetSignal(0, 0) & SIGBREAKF_CTRL_C) != 0;
}

static void FreeLines(struct MarkdownLines *lines)
{
    while (lines)
    {
        struct MarkdownLines *next = lines->next;

        amdt_textrows_free(&lines->rows);
        free(lines);
        lines = next;
    }
}

/* Replace the line list with rows for this width. On failure the previous
 * lines stay. The caller holds si_Lock, which keeps the superclass from
 * reading the list. */
static amdt_status RebuildLines(Class *cl, Object *o, struct List *linelist,
                                struct TextFont *font, ULONG width, BOOL cancellable)
{
    struct MarkdownData  *data = INST_DATA(cl, o);
    amdt_textrows_options options;
    amdt_textrows         rows;
    struct RastPort       rp;
    struct MarkdownLines *lines, *old;
    struct List           list;
    UWORD                 advance[256];
    UBYTE                 c;
    ULONG                 i, row = 0;
    amdt_status           status;

    InitRastPort(&rp);
    SetFont(&rp, font);
    for (i = 0; i < 256; i++)
    {
        c = i;
        advance[i] = TextLength(&rp, &c, 1);
    }

    memset(&options, 0, sizeof(options));
    options.width    = width;
    options.height   = font->tf_YSize;
    options.baseline = font->tf_Baseline;
    /* The rows only need a split of the font height. */
    if (!options.baseline || options.baseline >= options.height)
        options.baseline = options.height - 1;
    options.advance  = advance;
    if (cancellable)
        options.cancel = Cancelled;

    status = amdt_textrows_build(data->doc, &options, &rows);
    if (status != AMDT_OK)
        return status;

    lines = calloc(1, sizeof(*lines) + rows.run_count * sizeof(struct Line));
    if (!lines)
    {
        amdt_textrows_free(&rows);
        return AMDT_OUT_OF_MEMORY;
    }
    lines->rows           = rows;
    lines->options        = options;
    lines->options.cancel = NULL;
    memcpy(lines->advance, advance, sizeof(advance));
    lines->options.advance = lines->advance;

    {
        /* The superclass keeps pointers to the marked lines. Without a
         * GadgetInfo this only forgets them and draws nothing. */
        struct dtGeneral clear;

        clear.MethodID  = DTM_CLEARSELECTED;
        clear.dtg_GInfo = NULL;
        DoSuperMethodA(cl, o, (Msg)&clear);
    }

    NewList(&list);
    for (i = 0; i < rows.run_count; i++)
    {
        const amdt_textrun *run  = &rows.runs[i];
        struct Line        *line = &lines->line[i];

        line->ln_Text    = (STRPTR)rows.text + run->text;
        line->ln_TextLen = run->length;
        line->ln_XOffset = run->x;
        line->ln_YOffset = row * font->tf_YSize + font->tf_Baseline;
        line->ln_Width   = run->width;
        line->ln_Height  = font->tf_YSize;
        line->ln_Flags   = run->last ? LNF_LF : 0;
        /* Link colour and underline as in html.datatype. */
        line->ln_FgPen   = (run->style & AMDT_RUN_LINK) ? 3 : 1;
        line->ln_BgPen   = 0;
        line->ln_Style   = ((run->style & AMDT_RUN_BOLD)      ? FSF_BOLD       : 0) |
                           ((run->style & AMDT_RUN_ITALIC)    ? FSF_ITALIC     : 0) |
                           ((run->style & AMDT_RUN_UNDERLINE) ? FSF_UNDERLINED : 0);
        AddTail(&list, (struct Node *)line);
        if (run->last)
            row++;
    }

    if (data->lines)
        for (i = 0; i < data->backs; i++)
            data->back[i].top = amdt_textrows_same_row(&data->lines->rows, data->back[i].top, &rows);

    /* The superclass copies, writes and prints without si_Lock. A reader
     * must find a complete list, and the lines it is on must stay: the last
     * old node still points to the end of the list. */
    Forbid();
    NewList(linelist);
    if (rows.run_count)
    {
        linelist->lh_Head              = list.lh_Head;
        linelist->lh_TailPred          = list.lh_TailPred;
        linelist->lh_Head->ln_Pred     = (struct Node *)&linelist->lh_Head;
        linelist->lh_TailPred->ln_Succ = (struct Node *)&linelist->lh_Tail;
    }
    old         = data->lines;
    data->lines = lines;
    data->parts = 0;
    data->width = width;
    if (old && data->readers)
    {
        old->next     = data->retired;
        data->retired = old;
        old           = NULL;
    }
    Permit();
    FreeLines(old);

    return AMDT_OK;
}

/* How the document is shown, to come back to it; NULL if memory is short. */
static struct Visit *Remember(struct MarkdownData *data, struct DTSpecialInfo *si)
{
    struct Visit *visit = calloc(1, sizeof(*visit));
    ULONG         i;

    if (!visit)
        return NULL;
    strcpy(visit->path, data->path);
    if ((visit->rich = data->view != NULL))
        ViewHistory(data->view, &visit->history);
    else if (data->lines)
    {
        const amdt_textrows *rows = &data->lines->rows;

        visit->width = data->width;
        visit->focus = data->focus;
        visit->top   = si->si_TopVert;
        visit->left  = si->si_TopHoriz;
        visit->backs = data->backs;
        memcpy(visit->back, data->back, sizeof(visit->back));
        for (i = 0; i < rows->run_count; i++)
            if ((LONG)rows->runs[i].row >= visit->top && rows->runs[i].block != AMDT_NONE)
            {
                visit->block = rows->runs[i].block;
                break;
            }
    }
    return visit;
}

/* The row of the text to begin with. */
static void ArriveText(struct MarkdownData *data, struct DTSpecialInfo *si, struct TextFont *font, ULONG width, ULONG height,
                       const struct Visit *to, ULONG heading)
{
    const amdt_textrows *rows = &data->lines->rows;
    uint32_t             row = 0;
    ULONG                i, block;

    si->si_TopHoriz = 0;
    if (to && !to->rich && to->width == data->width)
    {
        row             = to->top;
        si->si_TopHoriz = to->left;
        if (to->focus < amdt_node_count(data->doc))
            data->focus = to->focus;
        data->backs = to->backs;
        memcpy(data->back, to->back, sizeof(data->back));
    }
    else if (to)
    {
        block = to->rich ? to->history.top.node : to->block;
        for (i = 0; i < rows->run_count; i++)
            if (rows->runs[i].block != AMDT_NONE && rows->runs[i].block <= block)
                row = rows->runs[i].row;
    }
    else if (heading == AMDT_NONE || !amdt_textrows_anchor_row(rows, heading, &row))
        row = 0;
    si->si_TopVert   = row;
    si->si_VertUnit  = font->tf_YSize;
    si->si_HorizUnit = font->tf_XSize;
    /* The superclass limits the position by these, not by those of the document
     * that goes. */
    si->si_TotVert   = rows->rows;
    si->si_VisVert   = height / si->si_VertUnit;
    si->si_TotHoriz  = (rows->width + si->si_HorizUnit - 1) / si->si_HorizUnit;
    si->si_VisHoriz  = width / si->si_HorizUnit;
}

/* Shows data->next in place of the document. This is ready before that goes:
 * if it fails the old one stays, and with AMDT_CANCELLED the next layout tries
 * again. The caller holds si_Lock. */
static amdt_status Exchange(Class *cl, Object *o, struct GadgetInfo *ginfo, struct List *linelist, struct TextFont *font,
                            ULONG width, ULONG height, BOOL cancellable)
{
    struct MarkdownData  *data = INST_DATA(cl, o);
    struct DTSpecialInfo *si   = (struct DTSpecialInfo *)G(o)->SpecialInfo;
    struct Document      *next = data->next;
    struct MarkdownView  *view = NULL;
    struct MarkdownLines *lines = NULL;
    struct Visit         *from = NULL, *to = data->returning && data->visits ? data->visit[data->visits - 1] : NULL;
    amdt_document        *doc = data->doc;
    ULONG                 backs = data->backs;
    STRPTR                buffer = NULL;
    amdt_status           status = AMDT_LIMIT;

    if (!to && !(from = Remember(data, si)))
        return AMDT_OUT_OF_MEMORY;
    if (!data->failed)
        status = ViewLayout(&view, next->doc, NULL, ginfo ? ginfo->gi_Screen : NULL, font, 0, 0, width, height, cancellable);
    if (status == AMDT_OK)
    {
        amdt_viewer_history place;

        if (to && !to->rich)
        {
            memset(&place, 0, sizeof(place)); /* of width 0: found again by its block */
            place.count           = 1;
            place.place[0].anchor = AMDT_NONE;
            place.top.node        = to->block;
        }
        status = ViewArrive(view, data->heading == AMDT_NONE ? 0 : data->heading, !to ? NULL : to->rich ? &to->history : &place);
        if (status != AMDT_OK)
        {
            ViewFree(view);
            view = NULL;
        }
    }
    if (status != AMDT_OK && status != AMDT_CANCELLED)
    {
        data->doc   = next->doc;
        data->backs = 0;
        status      = RebuildLines(cl, o, linelist, font, width, cancellable);
    }
    if (status != AMDT_OK)
    {
        data->doc   = doc;
        data->backs = backs;
        free(from);
        return status;
    }

    ViewFree(data->view);
    DropPictures(data);
    data->view   = view;
    data->failed = FALSE;
    data->focus  = data->linking = AMDT_NONE;
    data->parts  = 0;
    data->backs  = 0;
    if (view)
    {
        struct dtGeneral clear;

        clear.MethodID  = DTM_CLEARSELECTED;
        clear.dtg_GInfo = NULL;
        DoSuperMethodA(cl, o, (Msg)&clear);
    }
    else
    {
        ArriveText(data, si, font, width, height, to, data->heading);
        SetAttrs(o, DTA_TopVert, si->si_TopVert, DTA_TopHoriz, si->si_TopHoriz, TAG_DONE);
    }

    /* `next` becomes the document that goes, once nobody reads it. */
    GetDTAttrs(o, TDTA_Buffer, (IPTR)&buffer, TAG_DONE);
    strcpy(data->path, next->path);
    Forbid();
    SetAttrs(o, TDTA_Buffer, (IPTR)next->buffer, TDTA_BufferLen, next->length, TAG_DONE);
    data->doc    = next->doc;
    next->doc    = doc;
    next->buffer = buffer;
    if (view)
    {
        NewList(linelist);
        lines       = data->lines;
        data->lines = NULL;
        data->width = 0;
    }
    if (data->readers)
    {
        if (lines)
        {
            lines->next   = data->retired;
            data->retired = lines;
            lines         = NULL;
        }
        next->next = data->left;
        data->left = next;
        next       = NULL;
    }
    Permit();
    FreeLines(lines);
    FreeDocument(next);
    data->next  = NULL;
    data->moved = TRUE;

    if (to)
    {
        data->visits--;
        free(to);
    }
    else
    {
        if (data->visits == VISITS)
        {
            free(data->visit[0]);
            memmove(data->visit, data->visit + 1, --data->visits * sizeof(data->visit[0]));
        }
        data->visit[data->visits++] = from;
    }
    return AMDT_OK;
}

/* Releases si_Lock. A GM_RENDER that found it taken drew nothing: ask for
 * another one.
 *
 * GM_RENDER counts itself in missed and then tries the lock once more. If
 * that fails too, the lock is released after the count, so this function, in
 * whoever releases it, sees the count. Nobody resets missed, so no request
 * can be wiped out; two processes here at once ask twice at worst. Every
 * release of si_Lock while there is a view must come here. The two in
 * datatypes.library need not: its layout process sends DTA_Sync after its
 * release, and its input methods do not run for a view. */
static void Unlock(Class *cl, Object *o, struct GadgetInfo *ginfo)
{
    struct MarkdownData  *data = INST_DATA(cl, o);
    struct DTSpecialInfo *si   = (struct DTSpecialInfo *)G(o)->SpecialInfo;

    ULONG                 missed;

    ReleaseSemaphore(&si->si_Lock);
    __sync_synchronize(); /* the release before the read, on every processor */
    missed = data->missed;
    /* Without a GadgetInfo no window hears it: leave it to the next one. */
    if (missed != data->answered && ginfo)
    {
        struct TagItem tags[] = { { GA_ID, G(o)->GadgetID }, { DTA_Sync, TRUE }, { TAG_DONE, 0 } };

        data->answered = missed;
        Notify(o, ginfo, tags);
    }
}

/* For the superclass methods that read the line list while a view shows the
 * document. Takes si_Lock for the time of the text layout only. */
static void NeedLines(Class *cl, Object *o, struct GadgetInfo *ginfo)
{
    struct MarkdownData  *data = INST_DATA(cl, o);
    struct DTSpecialInfo *si   = (struct DTSpecialInfo *)G(o)->SpecialInfo;
    struct TextFont      *font = NULL;
    struct List          *linelist = NULL;
    struct IBox          *domain = NULL;

    if (!data->rich)
        return;
    ObtainSemaphore(&si->si_Lock);
    if (data->view && GetDTAttrs(o, DTA_TextFont,  (IPTR)&font,
                                    DTA_Domain,    (IPTR)&domain,
                                    TDTA_LineList, (IPTR)&linelist,
                                    TAG_DONE) == 3 && font && domain && linelist)
    {
        ULONG width = domain->Width > 0 ? domain->Width : 1;

        if (!data->lines || data->width != width)
            RebuildLines(cl, o, linelist, font, width, FALSE);
    }
    Unlock(cl, o, ginfo);
}

static IPTR Layout(Class *cl, Object *o, struct gpLayout *msg, BOOL cancellable)
{
    struct MarkdownData  *data = INST_DATA(cl, o);
    struct DTSpecialInfo *si   = (struct DTSpecialInfo *)G(o)->SpecialInfo;
    struct TextFont      *font;
    struct List          *linelist;
    struct IBox          *domain;
    struct ViewRange      range;
    amdt_status           status = AMDT_LIMIT;
    ULONG                 width, height, vunit, hunit, nominalv, nominalh, missed;
    struct MarkdownView  *before;
    amdt_status           exchanged = AMDT_LIMIT;
    const char           *news = NULL;
    const amdt_pictures  *pictures;
    BOOL                  quiet = FALSE;

    if (GetDTAttrs(o, DTA_TextFont,  (IPTR)&font,
                      DTA_Domain,    (IPTR)&domain,
                      TDTA_LineList, (IPTR)&linelist,
                      TAG_DONE) != 3 || !font || !domain || !linelist)
    {
        NotifyBusy(o, msg->gpl_GInfo, FALSE);
        return 0;
    }

    ObtainSemaphore(&si->si_Lock);

    width  = domain->Width  > 0 ? domain->Width  : 1;
    height = domain->Height > 0 ? domain->Height : 1;
    if (msg->gpl_Initial)
        data->width = 0; /* the font may have changed */

    /* Positions change their unit between view and text. */
    before = data->view;
    if (data->next)
    {
        exchanged = Exchange(cl, o, msg->gpl_GInfo, linelist, font, width, height, cancellable);
        if (exchanged == AMDT_OK && data->heading == AMDT_NONE)
            news = "Opened, but no heading there has the name asked for";
        else if (exchanged != AMDT_OK && exchanged != AMDT_CANCELLED)
        {
            FreeDocument(data->next);
            data->next = NULL;
            news       = "Not followed, memory is short";
        }
    }
    if (exchanged == AMDT_OK)
        status = data->view ? AMDT_OK : AMDT_LIMIT;
    else if (exchanged == AMDT_CANCELLED)
        status = AMDT_CANCELLED;
    else if (data->failed)
        data->failed = FALSE;
    else
    {
        pictures = data->pictures ? PicturesFor(data->pictures, data->depicted) : NULL;
        /* What the title tells stays when only pictures have come. */
        quiet  = data->view && data->message && pictures != data->depicted;
        status = ViewLayout(&data->view, data->doc, pictures, msg->gpl_GInfo ? msg->gpl_GInfo->gi_Screen : NULL, font,
                            data->view ? si->si_TopVert  : (LONG)(si->si_TopVert  * si->si_VertUnit  / VIEW_VERT_UNIT),
                            data->view ? si->si_TopHoriz : (LONG)(si->si_TopHoriz * si->si_HorizUnit / VIEW_HORIZ_UNIT),
                            width, height, cancellable);
        if (status == AMDT_OK)
            data->depicted = pictures;
    }
    if (status == AMDT_OK)
    {
        ViewGetRange(data->view, &range);
        vunit    = VIEW_VERT_UNIT;
        hunit    = VIEW_HORIZ_UNIT;
        nominalv = 480;
        nominalh = 640;
    }
    else if (status != AMDT_CANCELLED)
    {
        ULONG last, rows, columns;

        if (data->view)
        {
            ViewFree(data->view);
            data->view     = NULL;
            data->depicted = NULL;
            data->width    = 0;
        }
        status = AMDT_OK;
        if (data->width != width)
            status = RebuildLines(cl, o, linelist, font, width, cancellable);

        vunit    = font->tf_YSize;
        hunit    = font->tf_XSize; /* the superclass adopts si_HorizUnit */
        nominalv = 24 * vunit;
        nominalh = 80 * hunit;
        rows     = data->lines ? data->lines->rows.rows : 0;
        columns  = ((data->lines ? data->lines->rows.width : 0) + hunit - 1) / hunit;
        range.total    = rows;
        range.visible  = height / vunit;
        range.htotal   = columns;
        range.hvisible = width / hunit;
        last      = rows > (ULONG)range.visible ? rows - range.visible : 0;
        range.top = si->si_TopVert < 0 ? last : si->si_TopVert * (si->si_VertUnit > 0 ? (ULONG)si->si_VertUnit : vunit) / vunit;
        if ((ULONG)range.top > last)
            range.top = last;
        last       = columns > (ULONG)range.hvisible ? columns - range.hvisible : 0;
        range.left = si->si_TopHoriz < 0 ? last : si->si_TopHoriz * (si->si_HorizUnit > 0 ? (ULONG)si->si_HorizUnit : hunit) / hunit;
        if ((ULONG)range.left > last)
            range.left = last;
    }

    /* A gesture belongs to the view that it began in. */
    if (data->view != before)
        data->pressed = FALSE;
    if (data->view)
    {
        data->focus = data->linking = AMDT_NONE; /* of the text */
        data->parts = 0;
        data->backs = 0;
    }

    /* Cancelled means that a layout for a newer size follows. */
    if (status != AMDT_CANCELLED)
    {
        struct TagItem tags[] =
        {
            { GA_ID,            G(o)->GadgetID },
            { DTA_VisibleVert,  range.visible  },
            { DTA_TotalVert,    range.total    },
            { DTA_NominalVert,  nominalv       },
            { DTA_VertUnit,     vunit          },
            { DTA_TopVert,      range.top      },
            { DTA_VisibleHoriz, range.hvisible },
            { DTA_TotalHoriz,   range.htotal   },
            { DTA_NominalHoriz, nominalh       },
            { DTA_HorizUnit,    hunit          },
            { DTA_TopHoriz,     range.left     },
            { DTA_Title,        0              },
            { DTA_Busy,         FALSE          },
            { DTA_Sync,         TRUE           },
            { TAG_DONE,         0              }
        };

        ULONG i;

        data->missing = data->view ? ViewMissing(data->view) : amdt_text_missing(data->doc);
        for (i = 0; tags[i].ti_Tag != DTA_Title; i++);
        if (quiet)
            tags[i].ti_Tag = TAG_IGNORE;
        else
        {
            data->told      = 0;
            data->message   = news != NULL;
            tags[i].ti_Data = (IPTR)(news ? SetTitle(data, news) : PlainTitle(cl, o));
        }
        if (!data->view && si->si_VertUnit != (LONG)vunit)
            SetAttrs(o, DTA_TopVert, range.top, DTA_TopHoriz, range.left, TAG_DONE); /* was in the view's unit */
        si->si_VertUnit  = vunit;
        si->si_VisVert   = range.visible;
        si->si_TotVert   = range.total;
        si->si_HorizUnit = hunit;
        si->si_VisHoriz  = range.hvisible;
        si->si_TotHoriz  = range.htotal;
        if (data->view)
        {
            si->si_TopVert  = range.top;
            si->si_TopHoriz = range.left;
            StartPictures(cl, o, msg->gpl_GInfo);
        }
        data->rich = data->view != NULL;
        ReleaseSemaphore(&si->si_Lock);
        __sync_synchronize();
        missed = data->missed;
        if (msg->gpl_GInfo)
            data->answered = missed; /* DTA_Sync is among the tags */
        Notify(o, msg->gpl_GInfo, tags);
        return range.total;
    }
    Unlock(cl, o, msg->gpl_GInfo);

    return si->si_TotVert;
}

/* The view cannot draw (memory): lay out again, which then gives text. */
static void GiveUpView(Class *cl, Object *o, struct GadgetInfo *ginfo)
{
    struct MarkdownData *data = INST_DATA(cl, o);
    struct gpLayout      layout;

    if (data->failed || !ginfo)
        return;
    data->failed       = TRUE;
    data->pressed      = FALSE;
    layout.MethodID    = GM_LAYOUT;
    layout.gpl_GInfo   = ginfo;
    layout.gpl_Initial = FALSE;
    DoAsyncLayout(o, &layout);
}

/* The caller holds si_Lock. */
static void DrawView(Class *cl, Object *o, struct GadgetInfo *ginfo, struct RastPort *rp, BOOL update)
{
    struct MarkdownData  *data = INST_DATA(cl, o);
    struct DTSpecialInfo *si   = (struct DTSpecialInfo *)G(o)->SpecialInfo;
    struct IBox          *domain = NULL;

    if (GetDTAttrs(o, DTA_Domain, (IPTR)&domain, TAG_DONE) == 1 && domain &&
        ViewDraw(data->view, rp, domain->Left, domain->Top, si->si_TopVert, si->si_TopHoriz, update) != AMDT_OK)
        GiveUpView(cl, o, ginfo);
}

/* ---- links of the text ---- */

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

/* Bytes from..end of a run. */
static void DrawMarked(struct RastPort *rp, struct MarkdownLines *lines, ULONG i, ULONG from, ULONG end,
                       struct IBox *domain, struct DTSpecialInfo *si, struct TextFont *font)
{
    const amdt_textrun *run = &lines->rows.runs[i];
    LONG                x   = domain->Left + (LONG)run->x - si->si_TopHoriz * si->si_HorizUnit;
    ULONG               k;

    for (k = 0; k < from; k++)
        x += lines->advance[(UBYTE)lines->line[i].ln_Text[k]];
    SetSoftStyle(rp, lines->line[i].ln_Style, AskSoftStyle(rp));
    Move(rp, x, domain->Top + ((LONG)run->row - si->si_TopVert) * font->tf_YSize + font->tf_Baseline);
    Text(rp, lines->line[i].ln_Text + from, end - from);
}

/* The link shown with the keys and what a search found, over what the
 * superclass drew, in the colours of a marked text. Not by the pens of its
 * lines: the superclass fills the rest of a row with the last one. The caller
 * holds si_Lock. */
static void DrawFocus(Class *cl, Object *o, struct GadgetInfo *ginfo, struct RastPort *rp)
{
    struct MarkdownData  *data  = INST_DATA(cl, o);
    struct DTSpecialInfo *si    = (struct DTSpecialInfo *)G(o)->SpecialInfo;
    struct MarkdownLines *lines = data->lines;
    struct TextFont      *font = NULL, *oldfont;
    struct IBox          *domain = NULL;
    struct Region        *clip, *old;
    struct Rectangle      box;
    IPTR                  apen, bpen, mode, was;
    ULONG                 i;

    if (!lines || !ginfo || !ginfo->gi_DrInfo || !rp->Layer ||
        GetDTAttrs(o, DTA_TextFont, (IPTR)&font, DTA_Domain, (IPTR)&domain, TAG_DONE) != 2 || !font || !domain ||
        !(clip = NewRegion()))
        return;
    box.MinX = domain->Left;
    box.MinY = domain->Top;
    box.MaxX = domain->Left + domain->Width - 1;
    box.MaxY = domain->Top + domain->Height - 1;
    if (!OrRectRegion(clip, &box))
    {
        DisposeRegion(clip);
        return;
    }
    GetRPAttrs(rp, RPTAG_APen, (IPTR)&apen, RPTAG_BPen, (IPTR)&bpen, RPTAG_DrMd, (IPTR)&mode,
                   RPTAG_Font, (IPTR)&was, TAG_DONE);
    oldfont = (struct TextFont *)was;
    old = Clip(rp->Layer, clip);
    SetFont(rp, font);
    SetABPenDrMd(rp, ginfo->gi_DrInfo->dri_Pens[FILLTEXTPEN], ginfo->gi_DrInfo->dri_Pens[FILLPEN], JAM2);
    for (i = 0; i < lines->rows.run_count; i++)
    {
        const amdt_textrun *run = &lines->rows.runs[i];
        LONG                row = (LONG)run->row - si->si_TopVert;
        ULONG               p;

        if (row < 0 || row >= si->si_VisVert)
            continue;
        if (data->focus != AMDT_NONE && run->link == data->focus)
            DrawMarked(rp, lines, i, 0, run->length, domain, si, font);
        for (p = 0; p < data->parts; p++)
        {
            ULONG from = data->part[p].first > run->text ? data->part[p].first - run->text : 0;
            ULONG end  = data->part[p].end > run->text ? data->part[p].end - run->text : 0;

            if (end > run->length)
                end = run->length;
            if (from < end)
                DrawMarked(rp, lines, i, from, end, domain, si, font);
        }
    }
    SetSoftStyle(rp, FS_NORMAL, AskSoftStyle(rp));
    SetABPenDrMd(rp, apen, bpen, mode);
    SetFont(rp, oldfont);
    Clip(rp->Layer, old);
    DisposeRegion(clip);
}

/* Shows the text from this row and column, all of it drawn again, as the link
 * shown with the keys may be another. The caller holds si_Lock. */
static void ShowText(Object *o, struct GadgetInfo *ginfo, LONG top, LONG left)
{
    struct TagItem tags[] =
    {
        { GA_ID,        G(o)->GadgetID },
        { DTA_TopVert,  top            },
        { DTA_TopHoriz, left           },
        { DTA_Sync,     TRUE           },
        { TAG_DONE,     0              }
    };
    struct opSet   set = { OM_SET, tags, ginfo };

    DoMethodA(o, (Msg)&set);
    tags[3].ti_Tag = TAG_IGNORE; /* drawn already */
    Notify(o, ginfo, tags);
}

/* The caller holds si_Lock. */
static void FollowText(Class *cl, Object *o, struct GadgetInfo *ginfo, ULONG link)
{
    struct MarkdownData  *data = INST_DATA(cl, o);
    struct DTSpecialInfo *si   = (struct DTSpecialInfo *)G(o)->SpecialInfo;
    const amdt_textrows  *rows = &data->lines->rows;
    amdt_navigation       to;
    uint32_t              row;
    LONG                  last = (LONG)rows->rows > si->si_VisVert ? (LONG)rows->rows - si->si_VisVert : 0;

    if (link == AMDT_NONE ||
        amdt_action_navigation(data->doc, amdt_action_for_node(data->doc, link), &to) != AMDT_OK)
        return;
    if (Leave(cl, o, ginfo, &to))
        return;
    if (to.kind != AMDT_NAV_ANCHOR || !amdt_textrows_anchor_row(rows, to.anchor, &row))
        return;
    if ((LONG)row > last)
        row = last;
    if ((LONG)row == si->si_TopVert && !si->si_TopHoriz)
        return;
    if (data->backs == TEXT_BACK)
        memmove(data->back, data->back + 1, --data->backs * sizeof(data->back[0]));
    data->back[data->backs].top   = si->si_TopVert;
    data->back[data->backs].left  = si->si_TopHoriz;
    data->back[data->backs].focus = data->focus;
    data->backs++;
    ShowText(o, ginfo, row, 0);
}

/* The first position from which `first` to `last` are seen, moving as little
 * as possible; the start of them if there is no room for all. */
static LONG Reveal(LONG from, LONG visible, LONG first, LONG last)
{
    if (last >= from + visible)
        from = last - visible + 1;
    return first < from ? first : from;
}

/* A key for the links of the text; the caller holds si_Lock. */
static void HandleText(Class *cl, Object *o, struct GadgetInfo *ginfo, enum ViewInput input)
{
    struct MarkdownData  *data = INST_DATA(cl, o);
    struct DTSpecialInfo *si   = (struct DTSpecialInfo *)G(o)->SpecialInfo;
    LONG                  top = si->si_TopVert, left = si->si_TopHoriz;
    LONG                  visible = si->si_VisVert > 0 ? si->si_VisVert : 1;
    LONG                  columns = si->si_VisHoriz > 0 ? si->si_VisHoriz : 1;
    LONG                  unit = si->si_HorizUnit > 0 ? si->si_HorizUnit : 1;
    amdt_textbox          box;
    uint32_t              link;

    if (!data->lines)
        return;
    switch (input)
    {
    case VIEW_NEXT:
    case VIEW_PREVIOUS:
        link = data->focus;
        if (!amdt_textrows_link_box(&data->lines->rows, link, &box) ||
            (LONG)box.last < top || (LONG)box.first >= top + visible)
            link = AMDT_NONE; /* scrolled away: from what is seen */
        if (!amdt_textrows_next_link(&data->lines->rows, link, input == VIEW_NEXT ? 1 : -1, top, top + visible - 1, &link) ||
            !amdt_textrows_link_box(&data->lines->rows, link, &box))
            return;
        data->focus = link;
        data->parts = 0;
        ShowText(o, ginfo, Reveal(top, visible, box.first, box.last),
                 Reveal(left, columns, box.x / unit, (box.x + (box.width ? box.width - 1 : 0)) / unit));
        SayTarget(cl, o, ginfo, link, TRUE);
        break;
    case VIEW_OPEN:
        FollowText(cl, o, ginfo, data->focus);
        break;
    case VIEW_BACK:
        if (data->backs)
        {
            LONG last = si->si_TotVert > visible ? si->si_TotVert - visible : 0;

            data->backs--;
            top         = data->back[data->backs].top;
            left        = data->back[data->backs].left;
            data->focus = data->back[data->backs].focus;
            if (top > last)
                top = last;
            last = si->si_TotHoriz > columns ? si->si_TotHoriz - columns : 0;
            if (left > last)
                left = last;
        }
        else if (GoBack(cl, o, ginfo))
            return;
        else
            top = top > visible ? top - visible : 0; /* a page up, as the key does without this class */
        ShowText(o, ginfo, top, left);
        SayTarget(cl, o, ginfo, data->focus == AMDT_NONE ? 0 : data->focus, TRUE);
        break;
    default:
        break;
    }
}

/* The link shown as marked, AMDT_NONE = none; the caller holds si_Lock. */
static void FocusText(Class *cl, Object *o, struct GadgetInfo *ginfo, ULONG link)
{
    struct MarkdownData  *data = INST_DATA(cl, o);
    struct DTSpecialInfo *si   = (struct DTSpecialInfo *)G(o)->SpecialInfo;

    if (data->focus != link || data->parts)
    {
        data->focus = link;
        data->parts = 0;
        ShowText(o, ginfo, si->si_TopVert, si->si_TopHoriz);
    }
    SayTarget(cl, o, ginfo, link == AMDT_NONE ? 0 : link, TRUE);
}

/* After the superclass has had a mouse event: a click on a link follows it, and
 * any press takes the link shown with the keys away. While it is held down the
 * link is shown the same way. A drag is a selection. */
static void ClickText(Class *cl, Object *o, struct gpInput *msg)
{
    struct MarkdownData  *data  = INST_DATA(cl, o);
    struct DTSpecialInfo *si    = (struct DTSpecialInfo *)G(o)->SpecialInfo;
    struct InputEvent    *event = msg->gpi_IEvent;
    LONG                  x = msg->gpi_Mouse.X, y = msg->gpi_Mouse.Y;
    BOOL                  button = event->ie_Class == IECLASS_RAWMOUSE;
    ULONG                 pressed;
    uint32_t              link = AMDT_NONE;

    if (button && event->ie_Code == SELECTDOWN)
        data->linking = AMDT_NONE;
    else if (data->linking == AMDT_NONE)
        return;
    if (!AttemptSemaphore(&si->si_Lock))
    {
        data->linking = AMDT_NONE;
        return;
    }
    if (data->view || !data->lines || (si->si_Flags & DTSIF_LAYOUT))
        data->linking = AMDT_NONE;
    else
    {
        if (x >= 0 && y >= 0 && x < msg->gpi_GInfo->gi_Domain.Width && si->si_VertUnit > 0 &&
            y / si->si_VertUnit < si->si_VisVert)
            amdt_textrows_link_at(&data->lines->rows, y / si->si_VertUnit + si->si_TopVert,
                                  x + si->si_TopHoriz * si->si_HorizUnit, &link);
        if (button && event->ie_Code == SELECTDOWN)
        {
            data->linking = link;
            data->press_x = x;
            data->press_y = y;
            FocusText(cl, o, msg->gpi_GInfo, link);
        }
        else if (x - data->press_x >= TEXT_DRAG || data->press_x - x >= TEXT_DRAG ||
                 y - data->press_y >= TEXT_DRAG || data->press_y - y >= TEXT_DRAG)
        {
            data->linking = AMDT_NONE;
            FocusText(cl, o, msg->gpi_GInfo, AMDT_NONE);
        }
        else if (button && event->ie_Code == SELECTUP)
        {
            pressed       = data->linking;
            data->linking = AMDT_NONE;
            FocusText(cl, o, msg->gpi_GInfo, AMDT_NONE);
            if (pressed == link)
                FollowText(cl, o, msg->gpi_GInfo, link);
        }
    }
    Unlock(cl, o, msg->gpi_GInfo);
}

/* The drawing of the superclass, and the link shown with the keys. */
static IPTR RenderText(Class *cl, Object *o, struct gpRender *msg)
{
    struct MarkdownData  *data = INST_DATA(cl, o);
    struct DTSpecialInfo *si   = (struct DTSpecialInfo *)G(o)->SpecialInfo;
    IPTR                  retval;

    if ((data->focus == AMDT_NONE && !data->parts) || (si->si_Flags & DTSIF_LAYOUT))
        return DoSuperMethodA(cl, o, (Msg)msg);
    if (!AttemptSemaphore(&si->si_Lock))
    {
        /* The superclass will not get it either, and draws all the next time. */
        AROS_ATOMIC_INC(data->missed); /* see Unlock() */
        return DoSuperMethodA(cl, o, (Msg)msg);
    }
    retval = DoSuperMethodA(cl, o, (Msg)msg);
    if (!data->view && !(si->si_Flags & DTSIF_LAYOUT))
        DrawFocus(cl, o, msg->gpr_GInfo, msg->gpr_RPort);
    Unlock(cl, o, msg->gpr_GInfo);
    return retval;
}

IPTR Markdown__GM_RENDER(Class *cl, Object *o, struct gpRender *msg)
{
    struct MarkdownData  *data = INST_DATA(cl, o);
    struct DTSpecialInfo *si   = (struct DTSpecialInfo *)G(o)->SpecialInfo;

    if (!data->rich)
        return RenderText(cl, o, msg);
    /* The end of the layout asks for a new drawing. */
    if (si->si_Flags & DTSIF_LAYOUT)
        return 0;
    if (!AttemptSemaphore(&si->si_Lock))
    {
        AROS_ATOMIC_INC(data->missed); /* see Unlock() */
        __sync_synchronize();
        if (!AttemptSemaphore(&si->si_Lock))
            return 0;
    }
    if (data->view && !(si->si_Flags & DTSIF_LAYOUT))
        DrawView(cl, o, msg->gpr_GInfo, msg->gpr_RPort, msg->gpr_Redraw == GREDRAW_UPDATE);
    Unlock(cl, o, msg->gpr_GInfo);

    return 1;
}

/* What an input asked for; the caller holds si_Lock. */
static void Finish(Class *cl, Object *o, struct GadgetInfo *ginfo, enum ViewInput input, amdt_status status, struct ViewResult *now)
{
    struct MarkdownData  *data   = INST_DATA(cl, o);
    struct DTSpecialInfo *si     = (struct DTSpecialInfo *)G(o)->SpecialInfo;
    struct ViewResult     result = *now;
    struct RastPort      *rp;

    if (status != AMDT_OK)
    {
        free(result.text);
        GiveUpView(cl, o, ginfo);
        return;
    }
    if (result.scrolled)
    {
        struct ViewRange range;

        ViewGetRange(data->view, &range);
        si->si_TopVert  = range.top;
        si->si_TopHoriz = range.left;
    }
    if (result.redraw && (rp = ObtainGIRPort(ginfo)))
    {
        DrawView(cl, o, ginfo, rp, TRUE);
        ReleaseGIRPort(rp);
    }
    if (result.scrolled)
    {
        struct TagItem tags[] =
        {
            { GA_ID,        G(o)->GadgetID  },
            { DTA_TopVert,  si->si_TopVert  },
            { DTA_TopHoriz, si->si_TopHoriz },
            { TAG_DONE,     0               }
        };
        Notify(o, ginfo, tags);
    }
    if (result.link.document && Leave(cl, o, ginfo, &result.link))
        data->told = result.target;
    else
        SayTarget(cl, o, ginfo, result.target, input == VIEW_DOWN || input == VIEW_WORD || input >= VIEW_NEXT);
    if (result.text)
        ClipTextLater(cl, o, ginfo, SayCopied, result.text, result.length);
}

/* An event for the view; the caller holds si_Lock. */
static void Handle(Class *cl, Object *o, struct GadgetInfo *ginfo, enum ViewInput input, LONG x, LONG y)
{
    struct MarkdownData *data = INST_DATA(cl, o);
    struct ViewResult    result;
    amdt_status          status;

    if (input == VIEW_BACK && !ViewCanBack(data->view) && GoBack(cl, o, ginfo))
        return;
    status = ViewHandle(data->view, input, x, y, &result);
    Finish(cl, o, ginfo, input, status, &result);
}

/* ---- search ---- */

/* When shown as text; the caller holds si_Lock. */
static amdt_status ShowFound(Class *cl, Object *o, struct GadgetInfo *ginfo, const amdt_selection *found)
{
    struct MarkdownData  *data = INST_DATA(cl, o);
    struct DTSpecialInfo *si   = (struct DTSpecialInfo *)G(o)->SpecialInfo;
    const amdt_textrows  *rows = &data->lines->rows;
    LONG                  visible = si->si_VisVert > 0 ? si->si_VisVert : 1, columns = si->si_VisHoriz > 0 ? si->si_VisHoriz : 1;
    LONG                  unit = si->si_HorizUnit > 0 ? si->si_HorizUnit : 1, top = si->si_TopVert;
    uint32_t              i, k, count;
    ULONG                 x;
    amdt_status           status;

    status = amdt_textrows_parts(data->doc, &data->lines->options, found, data->part, FOUND_PARTS, &count);
    data->parts = status == AMDT_OK ? count : 0;
    if (status != AMDT_OK || !count)
        return status;
    data->found = *found;
    data->focus = AMDT_NONE;
    for (i = 0; i + 1 < rows->run_count && rows->runs[i].text + rows->runs[i].length <= data->part[0].first; i++);
    x = rows->runs[i].x;
    for (k = rows->runs[i].text; k < data->part[0].first; k++)
        x += data->lines->advance[(UBYTE)rows->text[k]];
    if ((LONG)rows->runs[i].row < top || (LONG)rows->runs[i].row >= top + visible)
        top = (LONG)rows->runs[i].row > visible / 3 ? (LONG)rows->runs[i].row - visible / 3 : 0;
    if (top > (LONG)rows->rows - visible)
        top = (LONG)rows->rows > visible ? (LONG)rows->rows - visible : 0;
    ShowText(o, ginfo, top, Reveal(si->si_TopHoriz, columns, x / unit, x / unit));
    return AMDT_OK;
}

static void Search(Class *cl, Object *o, struct GadgetInfo *ginfo, LONG direction)
{
    struct MarkdownData  *data = INST_DATA(cl, o);
    struct DTSpecialInfo *si   = (struct DTSpecialInfo *)G(o)->SpecialInfo;
    char                  text[2 * SEARCH_LENGTH], line[TITLE_LENGTH];
    amdt_selection        from, found;
    amdt_status           status;
    ULONG                 i, n = 0;
    int                   wrapped = 0;

    for (i = 0; data->search[i]; i++)
    {
        UBYTE c = data->search[i];

        if (c >= 0x80)
        {
            text[n++] = 0xc0 | c >> 6;
            c         = 0x80 | (c & 0x3f);
        }
        text[n++] = c;
    }
    memset(&found, 0, sizeof(found));
    memset(&from, 0, sizeof(from));
    ObtainSemaphore(&si->si_Lock);
    from.document = data->doc;
    if (data->view)
        status = ViewPlace(data->view, &from);
    else if (!data->lines)
        status = AMDT_INVALID_ARGUMENT;
    else
    {
        status = AMDT_OK;
        if (data->parts)
            from = data->found;
        else
            for (i = 0; i < data->lines->rows.run_count && (LONG)data->lines->rows.runs[i].row <= si->si_TopVert; i++)
                if (data->lines->rows.runs[i].block != AMDT_NONE)
                    from.start.node = from.end.node = data->lines->rows.runs[i].block;
    }
    if (status == AMDT_OK)
        status = amdt_search(data->doc, text, n, &from, direction, &found, &wrapped);
    if (status == AMDT_OK && found.document)
    {
        if (data->view)
        {
            struct ViewResult result;

            status = ViewShow(data->view, &found, &result);
            Finish(cl, o, ginfo, VIEW_SHOW, status, &result);
        }
        else
            status = ShowFound(cl, o, ginfo, &found);
    }
    if (status != AMDT_OK || !found.document || wrapped)
    {
        Append(line, Append(line, 0, status != AMDT_OK ? "The search did not work: " : !found.document ? "Not found: " :
                                     direction > 0 ? "Found, from the start again: " : "Found, from the end again: "), data->search);
        data->message = TRUE;
        Say(cl, o, ginfo, line);
        if (status != AMDT_OK || !found.document)
            Beep(cl, o, ginfo);
    }
    else if (!data->view)
        SayTarget(cl, o, ginfo, 0, TRUE);
    Unlock(cl, o, ginfo);
}

struct SearchJob
{
    Class         *cl;
    Object        *object;
    struct Window *window;
};

/* On its own process; the object waits for its end in StopProcesses(). What was
 * asked for goes back as a method: only then is there a GadgetInfo to draw
 * with, as Intuition uses one RastPort for those of all windows. */
static void SearchProcess(const char *text, ULONG length)
{
    struct SearchJob    *job  = (struct SearchJob *)text;
    struct MarkdownData *data = INST_DATA(job->cl, job->object);
    char                 wanted[SEARCH_LENGTH];
    LONG                 direction = 0;

    strcpy(wanted, data->search);
    data->searcher = FindTask(NULL);
    if (!data->leaving)
        direction = AskSearch(job->window, wanted, sizeof(wanted));
    if (direction && wanted[0] && !data->leaving)
    {
        struct dtTrigger again;

        strcpy(data->search, wanted);
        memset(&again, 0, sizeof(again));
        again.MethodID     = DTM_TRIGGER;
        again.dtt_Function = direction > 0 ? STM_SEARCH_NEXT : STM_SEARCH_PREV;
        DoDTMethodA(job->object, job->window, NULL, (Msg)&again);
    }
    Forbid();
    data->searcher  = NULL;
    data->searching = FALSE;
    Permit();
}

static void AskAndSearch(Class *cl, Object *o, struct GadgetInfo *ginfo)
{
    struct MarkdownData *data = INST_DATA(cl, o);
    struct SearchJob    *job;

    if (!ginfo || !ginfo->gi_Window)
        return;
    Forbid();
    if (data->searching)
    {
        if (data->searcher)
            Signal(data->searcher, SIGBREAKF_CTRL_F);
        Permit();
        return;
    }
    data->searching = TRUE;
    Permit();
    if ((job = malloc(sizeof(*job))))
    {
        job->cl     = cl;
        job->object = o;
        job->window = ginfo->gi_Window;
        if (RunLater(SearchProcess, "Markdown search", (char *)job, sizeof(*job)))
            return;
        free(job);
    }
    data->searching = FALSE;
    Beep(cl, o, ginfo);
}

/* On the way out of the window, or of the world. A document that is being read
 * is waited for. */
static void StopProcesses(Class *cl, Object *o)
{
    struct MarkdownData  *data = INST_DATA(cl, o);
    struct DTSpecialInfo *si   = (struct DTSpecialInfo *)G(o)->SpecialInfo;

    data->leaving = TRUE;
    while (data->searching || data->opening || data->beeping || data->loaders)
    {
        Forbid();
        if (data->searcher)
            Signal(data->searcher, SIGBREAKF_CTRL_C);
        Permit();
        Delay(2);
    }
    while ((si->si_Flags & DTSIF_LAYOUTPROC) || data->loaders) /* of the document that arrived last */
        Delay(2);
    data->leaving = FALSE;
}

/* A key while the object is active, which it is after a click on it. Only what
 * changes the selection is taken: any other key ends the activity and goes to
 * the window, which scrolls and follows links. */
static IPTR Key(Class *cl, Object *o, struct gpInput *msg)
{
    struct InputEvent *event = msg->gpi_IEvent;
    ULONG              qualifier = event->ie_Qualifier & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT | IEQUALIFIER_CONTROL |
                                   IEQUALIFIER_LALT | IEQUALIFIER_RALT | IEQUALIFIER_LCOMMAND | IEQUALIFIER_RCOMMAND);
    BOOL               shift = qualifier && !(qualifier & ~(IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT));

    if ((event->ie_Code & IECODE_UP_PREFIX) ||
        (event->ie_Code >= RAWKEY_LSHIFT && event->ie_Code <= RAWKEY_RAMIGA))
        return GMR_MEACTIVE;
    switch (shift ? event->ie_Code : 0xffff)
    {
    case CURSORLEFT:
        Handle(cl, o, msg->gpi_GInfo, VIEW_STEP, -1, 0);
        return GMR_MEACTIVE;
    case CURSORRIGHT:
        Handle(cl, o, msg->gpi_GInfo, VIEW_STEP, 1, 0);
        return GMR_MEACTIVE;
    case CURSORUP:
        Handle(cl, o, msg->gpi_GInfo, VIEW_LINE, -1, 0);
        return GMR_MEACTIVE;
    case CURSORDOWN:
        Handle(cl, o, msg->gpi_GInfo, VIEW_LINE, 1, 0);
        return GMR_MEACTIVE;
    }
    if (qualifier == IEQUALIFIER_CONTROL || qualifier == IEQUALIFIER_RCOMMAND)
    {
        struct InputEvent plain = *event;
        UBYTE             key;

        plain.ie_NextEvent = NULL;
        plain.ie_Qualifier = 0;
        if (MapRawKey(&plain, &key, 1, NULL) == 1 && key == 'a')
        {
            Handle(cl, o, msg->gpi_GInfo, VIEW_ALL, 0, 0);
            return GMR_MEACTIVE;
        }
    }
    return GMR_REUSE;
}

/* Also GM_HANDLEINPUT. */
IPTR Markdown__GM_GOACTIVE(Class *cl, Object *o, struct gpInput *msg)
{
    struct MarkdownData  *data  = INST_DATA(cl, o);
    struct DTSpecialInfo *si    = (struct DTSpecialInfo *)G(o)->SpecialInfo;
    struct InputEvent    *event = msg->gpi_IEvent;
    LONG                  x = msg->gpi_Mouse.X, y = msg->gpi_Mouse.Y;
    IPTR                  retval = GMR_MEACTIVE;

    /* Who gets GM_GOACTIVE gets all up to GM_GOINACTIVE, or the gesture ends:
     * a layout may change between view and text in the middle of it. */
    if (msg->MethodID == GM_GOACTIVE)
        data->active = data->rich;
    if (data->active != data->rich)
        return GMR_NOREUSE;
    if (!data->active)
    {
        retval = DoSuperMethodA(cl, o, (Msg)msg);
        if (event && (event->ie_Class == IECLASS_RAWMOUSE || event->ie_Class == IECLASS_TIMER))
            ClickText(cl, o, msg);
        return retval;
    }
    if (!event)
        return GMR_NOREUSE; /* activated without the mouse: nothing to do */
    if (!AttemptSemaphore(&si->si_Lock))
        return GMR_NOREUSE;
    if (!data->view || (si->si_Flags & DTSIF_LAYOUT))
        retval = GMR_NOREUSE;
    else if (event->ie_Class == IECLASS_TIMER)
    {
        if (data->pressed)
            Handle(cl, o, msg->gpi_GInfo, VIEW_TICK, x, y);
    }
    else if (event->ie_Class == IECLASS_RAWKEY)
    {
        if (!data->pressed)
            retval = Key(cl, o, msg);
    }
    else if (event->ie_Class == IECLASS_RAWMOUSE && event->ie_Code != IECODE_NOBUTTON && !data->pressed &&
             (event->ie_Code != SELECTDOWN || x < 0 || y < 0 || x >= msg->gpi_GInfo->gi_Domain.Width || y >= msg->gpi_GInfo->gi_Domain.Height))
        retval = event->ie_Code & IECODE_UP_PREFIX ? GMR_MEACTIVE : GMR_REUSE; /* another gadget, or the menu */
    else if (event->ie_Class == IECLASS_RAWMOUSE && event->ie_Code == SELECTDOWN)
    {
        ULONG secs = event->ie_TimeStamp.tv_secs, micros = event->ie_TimeStamp.tv_micro;
        BOOL  twice = data->secs && DoubleClick(data->secs, data->micros, secs, micros);

        Handle(cl, o, msg->gpi_GInfo, twice ? VIEW_WORD : VIEW_DOWN, x, y);
        data->pressed = TRUE;
        data->secs    = twice ? 0 : secs;
        data->micros  = micros;
    }
    else if (event->ie_Class == IECLASS_RAWMOUSE && event->ie_Code == SELECTUP)
    {
        /* Active from here on for the keys, unless the view has to go. */
        if (data->pressed)
        {
            char *text;
            ULONG length;

            data->pressed = FALSE;
            Handle(cl, o, msg->gpi_GInfo, VIEW_UP, x, y);
            /* As the superclass: what was selected goes to the clipboard,
             * unless the client uses drag selection for itself. */
            if (!data->failed && !(si->si_Flags & DTSIF_DRAGSELECT) &&
                ViewSelection(data->view, &text, &length) == AMDT_OK && text)
                ClipTextLater(cl, o, msg->gpi_GInfo, SayCopied, text, length);
        }
        if (data->failed || (si->si_Flags & DTSIF_DRAGSELECT))
            retval = GMR_NOREUSE;
    }
    else if (event->ie_Class == IECLASS_RAWMOUSE)
        Handle(cl, o, msg->gpi_GInfo, data->pressed ? VIEW_MOVE : VIEW_HOVER, x, y);
    Unlock(cl, o, msg->gpi_GInfo);

    return retval;
}

IPTR Markdown__GM_GOINACTIVE(Class *cl, Object *o, struct gpGoInactive *msg)
{
    struct MarkdownData  *data = INST_DATA(cl, o);
    struct DTSpecialInfo *si   = (struct DTSpecialInfo *)G(o)->SpecialInfo;

    if (!data->active)
        return DoSuperMethodA(cl, o, (Msg)msg);
    data->active = FALSE;
    /* If a layout has the lock, the next press ends the old gesture. */
    if (AttemptSemaphore(&si->si_Lock))
    {
        BOOL pressed = data->pressed;

        data->pressed = FALSE;
        if (data->view && (pressed || data->told))
            Handle(cl, o, msg->gpgi_GInfo, VIEW_CANCEL, 0, 0);
        Unlock(cl, o, msg->gpgi_GInfo);
    }
    return 0;
}

IPTR Markdown__OM_NEW(Class *cl, Object *o, struct opSet *msg)
{
    struct MarkdownData *data;
    STRPTR               buffer = NULL;
    IPTR                 length = 0;
    amdt_status          status;

    o = (Object *)DoSuperMethodA(cl, o, (Msg)msg);
    if (!o)
        return 0;

    data = INST_DATA(cl, o);
    memset(data, 0, sizeof(*data));
    data->focus   = AMDT_NONE;
    data->linking = AMDT_NONE;

    GetDTAttrs(o, TDTA_Buffer,    (IPTR)&buffer,
                  TDTA_BufferLen, (IPTR)&length,
                  TAG_DONE);

    if (GetTagData(DTA_SourceType, DTST_FILE, msg->ops_AttrList) == DTST_FILE)
        FullName((const char *)GetTagData(DTA_Name, 0, msg->ops_AttrList), data->path);
    status = amdt_text_parse(buffer, buffer ? length : 0, &data->doc);
    if (status == AMDT_OK)
        return (IPTR)o;

    CoerceMethod(cl, o, OM_DISPOSE);
    SetIoErr(status == AMDT_OUT_OF_MEMORY ? ERROR_NO_FREE_STORE :
             status == AMDT_LIMIT ? ERROR_OBJECT_TOO_LARGE : DTERROR_INVALID_DATA);
    return 0;
}

IPTR Markdown__OM_DISPOSE(Class *cl, Object *o, Msg msg)
{
    struct MarkdownData *data = INST_DATA(cl, o);
    struct List         *linelist = NULL;

    ClipForget(o);
    StopProcesses(cl, o);
    /* The list is in the superclass data, its nodes are ours. */
    if (GetDTAttrs(o, TDTA_LineList, (IPTR)&linelist, TAG_DONE) && linelist)
        NewList(linelist);
    ViewFree(data->view);
    FreePictures(data->pictures);
    FreeLines(data->lines);
    FreeLines(data->retired);
    amdt_free(data->doc);
    FreeDocument(data->next);
    while (data->visits)
        free(data->visit[--data->visits]);

    return DoSuperMethodA(cl, o, msg);
}

/* The window can close next: nobody may use it any more. */
IPTR Markdown__DTM_REMOVEDTOBJECT(Class *cl, Object *o, Msg msg)
{
    ClipForget(o);
    StopProcesses(cl, o);
    return DoSuperMethodA(cl, o, msg);
}

IPTR Markdown__OM_SET(Class *cl, Object *o, struct opSet *msg)
{
    IPTR retval = DoSuperMethodA(cl, o, (Msg)msg);

    /* The superclass redraws only objects of its own class. */
    if (retval && OCLASS(o) == cl)
    {
        struct RastPort *rp = ObtainGIRPort(msg->ops_GInfo);

        if (rp)
        {
            struct gpRender render;

            render.MethodID   = GM_RENDER;
            render.gpr_GInfo  = msg->ops_GInfo;
            render.gpr_RPort  = rp;
            render.gpr_Redraw = GREDRAW_UPDATE;
            DoMethodA(o, (Msg)&render);
            ReleaseGIRPort(rp);
            retval = 0;
        }
    }

    return retval;
}

/* Clients read both lists when they open the object. What only the superclass
 * knows is left out, as it does nothing here: selecting by a rectangle. */
static const ULONG methods[] = { DTM_COPY, DTM_CLEARSELECTED, DTM_WRITE, DTM_PRINT, DTM_TRIGGER, ~0 };

static const struct DTMethod triggers[] =
{
    { (STRPTR)"Next link",     (STRPTR)"NEXT_FIELD",     STM_NEXT_FIELD     },
    { (STRPTR)"Previous link", (STRPTR)"PREV_FIELD",     STM_PREV_FIELD     },
    { (STRPTR)"Open link",     (STRPTR)"ACTIVATE_FIELD", STM_ACTIVATE_FIELD },
    { (STRPTR)"Back",          (STRPTR)"RETRACE",        STM_RETRACE        },
    { (STRPTR)"Search...",     (STRPTR)"SEARCH",         STM_SEARCH         },
    { (STRPTR)"Search next",   (STRPTR)"SEARCH_NEXT",    STM_SEARCH_NEXT    },
    { (STRPTR)"Search previous", (STRPTR)"SEARCH_PREV",  STM_SEARCH_PREV    },
    { NULL,                    NULL,                     0                  }
};

IPTR Markdown__OM_GET(Class *cl, Object *o, struct opGet *msg)
{
    switch (msg->opg_AttrID)
    {
    case DTA_Methods:
        *msg->opg_Storage = (IPTR)methods;
        return TRUE;
    case DTA_TriggerMethods:
        *msg->opg_Storage = (IPTR)triggers;
        return TRUE;
    }
    return DoSuperMethodA(cl, o, (Msg)msg);
}

IPTR Markdown__DTM_TRIGGER(Class *cl, Object *o, struct dtTrigger *msg)
{
    struct MarkdownData  *data = INST_DATA(cl, o);
    struct DTSpecialInfo *si   = (struct DTSpecialInfo *)G(o)->SpecialInfo;
    enum ViewInput        input;

    if (data->arrived && data->opener == FindTask(NULL))
    {
        Arrive(cl, o, msg->dtt_GInfo);
        return TRUE;
    }
    switch (msg->dtt_Function & STMF_METHOD_MASK)
    {
    case STM_NEXT_FIELD:     input = VIEW_NEXT;     break;
    case STM_PREV_FIELD:     input = VIEW_PREVIOUS; break;
    case STM_ACTIVATE_FIELD: input = VIEW_OPEN;     break;
    case STM_RETRACE:        input = VIEW_BACK;     break;
    case STM_SEARCH:
    case STM_SEARCH_NEXT:
    case STM_SEARCH_PREV:
        if ((msg->dtt_Function & STMF_METHOD_MASK) == STM_SEARCH || !data->search[0] ||
            (data->searching && data->searcher != FindTask(NULL)))
            AskAndSearch(cl, o, msg->dtt_GInfo);
        else
            Search(cl, o, msg->dtt_GInfo, (msg->dtt_Function & STMF_METHOD_MASK) == STM_SEARCH_NEXT ? 1 : -1);
        return TRUE;
    default:                 return FALSE;
    }
    ObtainSemaphore(&si->si_Lock);
    if (data->view)
        Handle(cl, o, msg->dtt_GInfo, input, 0, 0);
    else
        HandleText(cl, o, msg->dtt_GInfo, input);
    Unlock(cl, o, msg->dtt_GInfo);
    return TRUE;
}

IPTR Markdown__GM_LAYOUT(Class *cl, Object *o, struct gpLayout *msg)
{
    IPTR retval;

    NotifyBusy(o, msg->gpl_GInfo, TRUE);
    retval = DoSuperMethodA(cl, o, (Msg)msg);

    return retval + DoAsyncLayout(o, msg);
}

/* Layout on the caller's process. */
IPTR Markdown__DTM_PROCLAYOUT(Class *cl, Object *o, struct gpLayout *msg)
{
    NotifyBusy(o, msg->gpl_GInfo, TRUE);
    DoSuperMethodA(cl, o, (Msg)msg);

    return Layout(cl, o, msg, FALSE);
}

/* Called by datatypes.library on the layout process. */
IPTR Markdown__DTM_ASYNCLAYOUT(Class *cl, Object *o, struct gpLayout *msg)
{
    return Layout(cl, o, msg, TRUE);
}

/* While the document and its lines are read without si_Lock, what is replaced is
 * kept. */
static void BeginRead(struct MarkdownData *data)
{
    Forbid();
    data->readers++;
    Permit();
}

static void EndRead(struct MarkdownData *data)
{
    struct MarkdownLines *lines = NULL;
    struct Document      *left = NULL, *next;

    Forbid();
    if (!--data->readers)
    {
        lines         = data->retired;
        data->retired = NULL;
        left          = data->left;
        data->left    = NULL;
    }
    Permit();
    FreeLines(lines);
    for (; left; left = next)
    {
        next = left->next;
        FreeDocument(left);
    }
}

/* The superclass reads the line list, possibly on another process, while a
 * layout may replace it. Holding si_Lock all that time would stop the application
 * at its next layout until the printer is done. */
static IPTR ReadLines(Class *cl, Object *o, Msg msg)
{
    struct MarkdownData *data = INST_DATA(cl, o);
    IPTR                 retval;

    BeginRead(data);
    NeedLines(cl, o, ((struct dtGeneral *)msg)->dtg_GInfo);
    retval = DoSuperMethodA(cl, o, msg);

    EndRead(data);

    return retval;
}

/* The text selected in the view, or found when shown as text; or NULL. */
static char *Selected(Class *cl, Object *o, struct GadgetInfo *ginfo, ULONG *length)
{
    struct MarkdownData  *data = INST_DATA(cl, o);
    struct DTSpecialInfo *si   = (struct DTSpecialInfo *)G(o)->SpecialInfo;
    char                 *text = NULL;
    size_t                size;

    if (!data->rich && !data->parts)
        return NULL;
    ObtainSemaphore(&si->si_Lock);
    if (data->view)
        ViewSelection(data->view, &text, length);
    else if (data->parts && amdt_selection_copy(data->doc, &data->found, NULL, 0, &size) == AMDT_OK &&
             (text = malloc(size + 1)))
    {
        amdt_selection_copy(data->doc, &data->found, text, size + 1, &size);
        *length = size;
    }
    Unlock(cl, o, ginfo);
    return text;
}

IPTR Markdown__DTM_CLEARSELECTED(Class *cl, Object *o, struct dtGeneral *msg)
{
    struct MarkdownData  *data = INST_DATA(cl, o);
    struct DTSpecialInfo *si   = (struct DTSpecialInfo *)G(o)->SpecialInfo;

    if (!data->rich && !data->parts)
        return DoSuperMethodA(cl, o, (Msg)msg);
    ObtainSemaphore(&si->si_Lock);
    if (data->view)
        Handle(cl, o, msg->dtg_GInfo, VIEW_CLEAR, 0, 0);
    else
        FocusText(cl, o, msg->dtg_GInfo, data->focus);
    Unlock(cl, o, msg->dtg_GInfo);
    return 1;
}

/* The whole document, extracted like a selection. NULL if memory is short. */
static char *WholeText(Class *cl, Object *o, ULONG *length)
{
    struct MarkdownData *data = INST_DATA(cl, o);
    amdt_document       *doc;
    amdt_selection       all;
    size_t               size = 0;
    char                *text = NULL;

    BeginRead(data);
    doc = data->doc;
    if (amdt_selection_all(doc, &all) == AMDT_OK &&
        (!all.document || amdt_selection_copy(doc, &all, NULL, 0, &size) == AMDT_OK) &&
        size <= MAX_TEXT && (text = malloc(size + 1)) &&
        all.document && amdt_selection_copy(doc, &all, text, size + 1, &size) != AMDT_OK)
    {
        free(text);
        text = NULL;
    }
    EndRead(data);
    *length = size;
    return text;
}

/* The selection, or the whole document as text. The superclass has no
 * selection to offer: it copies and forgets it when the button goes up. */
IPTR Markdown__DTM_COPY(Class *cl, Object *o, struct dtGeneral *msg)
{
    ULONG length;
    char *text = Selected(cl, o, msg->dtg_GInfo, &length);
    BOOL  done;

    if (!text && !(text = WholeText(cl, o, &length)))
        return 0;
    done = length && ClipText(text, length); /* no text: the clipboard keeps its own */
    if (length)
        SayCopied(cl, o, msg->dtg_GInfo, done, Characters(text, length));
    free(text);
    return done;
}

/* Raw is the selected text, or the source; IFF is FTXT. */
IPTR Markdown__DTM_WRITE(Class *cl, Object *o, struct dtWrite *msg)
{
    struct MarkdownData *data = INST_DATA(cl, o);
    ULONG                length;
    char                *text = msg->dtw_FileHandle ? Selected(cl, o, msg->dtw_GInfo, &length) : NULL;
    IPTR                 retval;

    if (!text && (msg->dtw_Mode == DTWM_RAW || !msg->dtw_FileHandle))
    {
        BeginRead(data);
        retval = DoSuperMethodA(cl, o, (Msg)msg); /* the source */
        EndRead(data);
        return retval;
    }
    if (!text && !(text = WholeText(cl, o, &length)))
        return FALSE;
    if (msg->dtw_Mode == DTWM_RAW)
        retval = Write(msg->dtw_FileHandle, text, length) == (LONG)length;
    else
        retval = WriteText(msg->dtw_FileHandle, text, length);
    free(text);
    return retval;
}

/* The superclass copies text marked in its lines: give it what the document
 * has there, as Unicode too. This can be its copy process, while a process
 * that holds si_Lock waits for it: no lock here. That same process keeps the
 * lines from being replaced. */
IPTR Markdown__TDTM_GETMARKED(Class *cl, Object *o, struct tdtGetMarked *msg)
{
    struct MarkdownData  *data  = INST_DATA(cl, o);
    struct MarkdownLines *lines = data->lines;
    amdt_selection        marked;
    size_t                size = 0;
    char                 *text, *latin;

    if (!lines || msg->tgm_FirstLine < lines->line || msg->tgm_LastLine < msg->tgm_FirstLine ||
        msg->tgm_LastLine >= lines->line + lines->rows.run_count)
        return FALSE;
    if (amdt_textrows_locate(data->doc, &lines->options, &lines->rows,
                             msg->tgm_FirstLine - lines->line, msg->tgm_FirstPos,
                             msg->tgm_LastLine - lines->line, msg->tgm_LastPos, &marked) != AMDT_OK ||
        !marked.document || amdt_selection_copy(data->doc, &marked, NULL, 0, &size) != AMDT_OK ||
        !size || size > MAX_TEXT)
        return FALSE;
    text  = AllocVec(size + 1, MEMF_ANY);
    latin = AllocVec(2 * size, MEMF_ANY);
    if (!text || !latin || amdt_selection_copy(data->doc, &marked, text, size + 1, &size) != AMDT_OK)
    {
        FreeVec(text);
        FreeVec(latin);
        return FALSE;
    }
    msg->tgm_Text    = latin;
    msg->tgm_TextLen = amdt_text_latin1(text, size, latin);
    msg->tgm_UTF8    = text;
    msg->tgm_UTF8Len = size;
    return TRUE;
}

IPTR Markdown__DTM_PRINT(Class *cl, Object *o, Msg msg)
{
    return ReadLines(cl, o, msg);
}
