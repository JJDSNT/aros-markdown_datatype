/* markdown.datatype: read-only Markdown for DataTypes clients.
 *
 * A subclass of text.datatype. The superclass loads the file, owns the font
 * and draws, scrolls, selects and copies the line list; this class parses
 * the source once and rebuilds that list for the width of the object. */
#include <stdlib.h>
#include <string.h>

#include <exec/types.h>
#include <exec/memory.h>
#include <graphics/text.h>
#include <intuition/gadgetclass.h>
#include <intuition/cghooks.h>
#include <datatypes/datatypes.h>
#include <datatypes/datatypesclass.h>
#include <datatypes/textclass.h>

#include <clib/alib_protos.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/utility.h>
#include <proto/datatypes.h>

#include <aros/symbolsets.h>

#include "markdown_intern.h"

ADD2LIBS("datatypes/text.datatype", 0, struct Library *, TextBase)

#define G(o) ((struct Gadget *)(o))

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
    lines->rows = rows;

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

static IPTR Layout(Class *cl, Object *o, struct gpLayout *msg, BOOL cancellable)
{
    struct MarkdownData  *data = INST_DATA(cl, o);
    struct DTSpecialInfo *si   = (struct DTSpecialInfo *)G(o)->SpecialInfo;
    struct TextFont      *font;
    struct List          *linelist;
    struct IBox          *domain;
    STRPTR                title;
    amdt_status           status = AMDT_OK;
    ULONG                 width, unit, total, visible, htotal, hvisible, top, left;

    if (GetDTAttrs(o, DTA_TextFont,  (IPTR)&font,
                      DTA_Domain,    (IPTR)&domain,
                      DTA_ObjName,   (IPTR)&title,
                      TDTA_LineList, (IPTR)&linelist,
                      TAG_DONE) != 4 || !font || !domain || !linelist)
    {
        NotifyBusy(o, msg->gpl_GInfo, FALSE);
        return 0;
    }

    ObtainSemaphore(&si->si_Lock);

    width = domain->Width > 0 ? domain->Width : 1;
    if (msg->gpl_Initial || data->width != width)
        status = RebuildLines(cl, o, linelist, font, width, cancellable);

    unit     = font->tf_XSize; /* the superclass adopts si_HorizUnit */
    total    = data->lines ? data->lines->rows.rows : 0;
    visible  = domain->Height > 0 ? domain->Height / font->tf_YSize : 0;
    htotal   = ((data->lines ? data->lines->rows.width : 0) + unit - 1) / unit;
    hvisible = width / unit;
    top      = total  > visible  ? total  - visible  : 0;
    left     = htotal > hvisible ? htotal - hvisible : 0;
    if (si->si_TopVert >= 0 && (ULONG)si->si_TopVert < top)
        top = si->si_TopVert;
    if (si->si_TopHoriz >= 0 && (ULONG)si->si_TopHoriz < left)
        left = si->si_TopHoriz;

    si->si_VertUnit  = font->tf_YSize;
    si->si_VisVert   = visible;
    si->si_TotVert   = total;
    si->si_HorizUnit = unit;
    si->si_VisHoriz  = hvisible;
    si->si_TotHoriz  = htotal;

    ReleaseSemaphore(&si->si_Lock);

    /* Cancelled means that a layout for a newer size follows. */
    if (status != AMDT_CANCELLED)
    {
        struct TagItem tags[] =
        {
            { GA_ID,            G(o)->GadgetID      },
            { DTA_VisibleVert,  visible             },
            { DTA_TotalVert,    total               },
            { DTA_NominalVert,  24 * font->tf_YSize },
            { DTA_VertUnit,     font->tf_YSize      },
            { DTA_TopVert,      top                 },
            { DTA_VisibleHoriz, hvisible            },
            { DTA_TotalHoriz,   htotal              },
            { DTA_NominalHoriz, 80 * font->tf_XSize },
            { DTA_HorizUnit,    unit                },
            { DTA_TopHoriz,     left                },
            { DTA_Title,        (IPTR)title         },
            { DTA_Busy,         FALSE               },
            { DTA_Sync,         TRUE                },
            { TAG_DONE,         0                   }
        };
        Notify(o, msg->gpl_GInfo, tags);
    }

    return total;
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

    GetDTAttrs(o, TDTA_Buffer,    (IPTR)&buffer,
                  TDTA_BufferLen, (IPTR)&length,
                  TAG_DONE);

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

    /* The list is in the superclass data, its nodes are ours. */
    if (GetDTAttrs(o, TDTA_LineList, (IPTR)&linelist, TAG_DONE) && linelist)
        NewList(linelist);
    FreeLines(data->lines);
    FreeLines(data->retired);
    amdt_free(data->doc);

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

/* Also DTM_WRITE and DTM_PRINT. The superclass reads the line list, possibly on another
 * process, while a layout may replace it. Holding si_Lock instead would stop
 * the application at its next layout until the printer is done. */
IPTR Markdown__DTM_COPY(Class *cl, Object *o, Msg msg)
{
    struct MarkdownData  *data = INST_DATA(cl, o);
    struct MarkdownLines *unused = NULL;
    IPTR                  retval;

    Forbid();
    data->readers++;
    Permit();

    retval = DoSuperMethodA(cl, o, msg);

    Forbid();
    if (!--data->readers)
    {
        unused        = data->retired;
        data->retired = NULL;
    }
    Permit();
    FreeLines(unused);

    return retval;
}
