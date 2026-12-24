/* Links to web addresses and mail, through the optional openurl.library. */
#include <stdlib.h>

#include <intuition/intuition.h>
#include <libraries/openurl.h>

#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#define __NOLIBBASE__
#include <proto/openurl.h>

#include <aros/atomic.h>

#include "clip.h"
#include "link.h"

#define SHOWN 60 /* characters of an address in the requester */

static volatile ULONG opening;

static void Tell(const char *format, const char *address, ULONG length)
{
    struct EasyStruct es = { sizeof(es), 0, "markdown.datatype", (STRPTR)format, "OK" };
    char              shown[SHOWN + 4];
    ULONG             i;
    CONST_STRPTR      args[1] = { shown };

    for (i = 0; i < length && i < SHOWN; i++)
        shown[i] = address[i];
    if (i < length)
        for (; i < SHOWN + 3; i++)
            shown[i] = '.';
    shown[i] = 0;
    EasyRequestArgs(NULL, &es, NULL, (RAWARG)args);
}

static void FollowLink(const char *address, ULONG length)
{
    struct Library *OpenURLBase = OpenLibrary(OPENURLNAME, 3);
    struct TagItem  none[] = { { TAG_DONE, 0 } };

    if (!OpenURLBase)
        Tell("This link needs openurl.library, which is not installed:\n%s", address, length);
    else
    {
        BOOL done = URL_OpenA((STRPTR)address, none) != 0;

        CloseLibrary(OpenURLBase);
        if (!done)
            Tell("No program was found for this link. Choose one with Prefs/OpenURL:\n%s", address, length);
    }
    Delay(50); /* the key that repeats opens it once */
    AROS_ATOMIC_DEC(opening);
}

BOOL OpenLink(const amdt_navigation *link)
{
    size_t length;
    char  *address;

    if (amdt_action_address(link, NULL, 0, &length) != AMDT_OK)
        return FALSE;
    Forbid();
    if (opening)
    {
        Permit();
        return TRUE;
    }
    opening = 1;
    Permit();
    if ((address = malloc(length + 1)) && amdt_action_address(link, address, length + 1, &length) == AMDT_OK &&
        RunLater(FollowLink, "Markdown link", address, length))
        return TRUE;
    free(address);
    opening = 0;
    return FALSE;
}
