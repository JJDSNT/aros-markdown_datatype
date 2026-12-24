/* The window that asks what to search for, with gadtools.library. */
#include <string.h>

#include <dos/dos.h>
#include <devices/inputevent.h>
#include <intuition/gadgetclass.h>
#include <intuition/sghooks.h>
#include <libraries/gadtools.h>

#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#define __NOLIBBASE__
#include <proto/gadtools.h>

#include <aros/asmcall.h>

#include "search.h"

enum { TEXT_ID = 1, NEXT_ID, PREVIOUS_ID };

#define ESCAPE     27
#define ESCAPE_KEY 0x45

/* An active string gadget keeps Escape to itself: let it end the input. */
AROS_UFH3S(IPTR, EditKey, AROS_UFHA(struct Hook *, hook, A0), AROS_UFHA(struct SGWork *, work, A2), AROS_UFHA(ULONG *, command, A1))
{
    AROS_USERFUNC_INIT

    if (*command != SGH_KEY)
        return 0;
    if (work->IEvent->ie_Code == ESCAPE_KEY)
    {
        work->Actions = SGA_USE | SGA_END;
        work->Code    = ESCAPE;
    }
    return ~0;

    AROS_USERFUNC_EXIT
}

static ULONG Width(struct RastPort *rp, CONST_STRPTR text)
{
    return TextLength(rp, text, strlen(text)) + 16;
}

/* What an event answers: 1, -1, 0 = nothing, 2 = go on. */
static LONG Answer(struct Window *window, struct Gadget *input, ULONG class, UWORD code, struct Gadget *gadget)
{
    switch (class)
    {
    case IDCMP_ACTIVEWINDOW: /* not before: a gadget of another window cannot be active */
        ActivateGadget(input, window, NULL);
        break;
    case IDCMP_CLOSEWINDOW:
        return 0;
    case IDCMP_VANILLAKEY:
        switch (code)
        {
        case ESCAPE:
            return 0;
        case 'n':
        case 'N':
            return 1;
        case 'p':
        case 'P':
            return -1;
        }
        ActivateGadget(input, window, NULL);
        break;
    case IDCMP_GADGETUP:
        if (gadget->GadgetID == TEXT_ID)
            return code == 9 ? 2 : code == ESCAPE ? 0 : 1; /* Tab leaves it, Return means it */
        return gadget->GadgetID == NEXT_ID ? 1 : -1;
    }
    return 2;
}

LONG AskSearch(struct Window *over, char *text, ULONG size)
{
    struct Library   *GadToolsBase = OpenLibrary("gadtools.library", 39);
    struct Screen    *screen = over->WScreen;
    struct Window    *window = NULL;
    struct Gadget    *list = NULL, *gadget, *input;
    struct NewGadget  new;
    struct RastPort   rp;
    struct TextFont  *font;
    APTR              visual = NULL;
    struct Hook       edit = { { NULL, NULL }, (HOOKFUNC)EditKey, NULL, NULL };
    LONG              answer = 0, width, height, x, y, next, previous;

    if (!GadToolsBase)
    {
        DisplayBeep(screen);
        return 0;
    }
    font = OpenFont(screen->Font);
    if (font && (visual = GetVisualInfoA(screen, NULL)) && (gadget = CreateContext(&list)))
    {
        struct TagItem string[] = { { GTST_String, (IPTR)text }, { GTST_MaxChars, size - 1 },
                                    { GTST_EditHook, (IPTR)&edit }, { TAG_DONE, 0 } };
        struct TagItem button[] = { { GT_Underscore, '_' }, { TAG_DONE, 0 } };

        InitRastPort(&rp);
        SetFont(&rp, font);
        height   = font->tf_YSize + 6;
        next     = Width(&rp, "Next");
        previous = Width(&rp, "Previous");
        width    = next + previous + 8 > 240 ? next + previous + 8 : 240;

        memset(&new, 0, sizeof(new));
        new.ng_VisualInfo = visual;
        new.ng_TextAttr   = screen->Font;
        new.ng_LeftEdge   = screen->WBorLeft + 8;
        new.ng_TopEdge    = screen->WBorTop + screen->Font->ta_YSize + 1 + 6;
        new.ng_Width      = width;
        new.ng_Height     = height;
        new.ng_GadgetID   = TEXT_ID;
        input = gadget    = CreateGadgetA(STRING_KIND, gadget, &new, string);

        new.ng_TopEdge   += height + 6;
        new.ng_Width      = next;
        new.ng_GadgetText = "_Next";
        new.ng_GadgetID   = NEXT_ID;
        new.ng_Flags      = PLACETEXT_IN;
        gadget            = CreateGadgetA(BUTTON_KIND, gadget, &new, button);

        new.ng_LeftEdge  += width - previous;
        new.ng_Width      = previous;
        new.ng_GadgetText = "_Previous";
        new.ng_GadgetID   = PREVIOUS_ID;
        gadget            = CreateGadgetA(BUTTON_KIND, gadget, &new, button);

        x = over->LeftEdge + (over->Width - width) / 2;
        y = over->TopEdge + (over->Height - height * 3) / 2;
        if (gadget)
            window = OpenWindowTags(NULL, WA_CustomScreen, (IPTR)screen, WA_Title, (IPTR)"Search", WA_Left, x > 0 ? x : 0,
                                    WA_Top, y > 0 ? y : 0, WA_InnerWidth, width + 16, WA_InnerHeight, height * 2 + 18,
                                    WA_AutoAdjust, TRUE, WA_DragBar, TRUE, WA_DepthGadget, TRUE, WA_CloseGadget, TRUE,
                                    WA_Activate, TRUE, WA_SmartRefresh, TRUE, WA_Gadgets, (IPTR)list,
                                    WA_IDCMP, STRINGIDCMP | BUTTONIDCMP | IDCMP_CLOSEWINDOW | IDCMP_VANILLAKEY |
                                              IDCMP_ACTIVEWINDOW | IDCMP_REFRESHWINDOW,
                                    TAG_DONE);
    }
    if (window)
    {
        GT_RefreshWindow(window, NULL);
        for (answer = 2; answer == 2;)
        {
            ULONG                got = Wait(1UL << window->UserPort->mp_SigBit | SIGBREAKF_CTRL_C | SIGBREAKF_CTRL_F);
            struct IntuiMessage *message;

            if (got & SIGBREAKF_CTRL_F)
            {
                WindowToFront(window);
                ActivateWindow(window);
            }
            while (answer == 2 && (message = GT_GetIMsg(window->UserPort)))
            {
                ULONG          class   = message->Class;
                UWORD          code    = message->Code;
                struct Gadget *address = (struct Gadget *)message->IAddress;

                GT_ReplyIMsg(message);
                if (class == IDCMP_REFRESHWINDOW)
                {
                    GT_BeginRefresh(window);
                    GT_EndRefresh(window, TRUE);
                }
                else
                    answer = Answer(window, input, class, code, address);
            }
            if (got & SIGBREAKF_CTRL_C)
                answer = 0;
        }
        if (answer)
        {
            strncpy(text, ((struct StringInfo *)input->SpecialInfo)->Buffer, size - 1);
            text[size - 1] = 0;
        }
        CloseWindow(window);
    }
    else
        DisplayBeep(screen);
    FreeGadgets(list);
    if (visual)
        FreeVisualInfo(visual);
    if (font)
        CloseFont(font);
    CloseLibrary(GadToolsBase);
    return answer;
}
