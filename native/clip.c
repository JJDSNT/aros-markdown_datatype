/* Text to the clipboard and to IFF files. */
#include <stdlib.h>
#include <string.h>

#include <exec/memory.h>
#include <dos/dostags.h>
#include <devices/clipboard.h>
#include <libraries/iffparse.h>

#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/iffparse.h>

#include <aros/atomic.h>
#include <aros/symbolsets.h>

#include "amdt_textrows.h"
#include "clip.h"

ADD2LIBS("iffparse.library", 0, struct Library *, IFFParseBase)

struct ClipJob
{
    struct Message message;
    void         (*run)(const char *text, ULONG length);
    char          *text;
    ULONG          length;
};

static volatile ULONG jobs; /* processes that run code of this module */

static BOOL Chunk(struct IFFHandle *iff, LONG id, const char *data, ULONG length)
{
    return !PushChunk(iff, 0, id, IFFSIZE_UNKNOWN) &&
           WriteChunkBytes(iff, (APTR)data, length) == (LONG)length && !PopChunk(iff);
}

/* iff is set up for a stream; the caller opened it. */
static BOOL WriteFTXT(struct IFFHandle *iff, const char *text, ULONG length)
{
    char *latin = malloc(2 * (size_t)length + 1);
    BOOL  done = FALSE;

    if (latin && !OpenIFF(iff, IFFF_WRITE))
    {
        done = !PushChunk(iff, MAKE_ID('F','T','X','T'), ID_FORM, IFFSIZE_UNKNOWN) &&
               Chunk(iff, MAKE_ID('C','H','R','S'), latin, amdt_text_latin1(text, length, latin)) &&
               Chunk(iff, MAKE_ID('U','T','F','8'), text, length) && !PopChunk(iff);
        CloseIFF(iff);
    }
    free(latin);
    return done;
}

BOOL WriteText(BPTR file, const char *text, ULONG length)
{
    struct IFFHandle *iff = AllocIFF();
    BOOL              done;

    if (!iff)
        return FALSE;
    iff->iff_Stream = (IPTR)file;
    InitIFFasDOS(iff);
    done = WriteFTXT(iff, text, length);
    FreeIFF(iff);
    return done;
}

BOOL ClipText(const char *text, ULONG length)
{
    struct IFFHandle *iff = AllocIFF();
    BOOL              done = FALSE;

    if (!iff)
        return FALSE;
    if ((iff->iff_Stream = (IPTR)OpenClipboard(0)))
    {
        InitIFFasClip(iff);
        done = WriteFTXT(iff, text, length);
        /* CloseIFF() ends the clip with CMD_UPDATE and does not tell how that
         * went; the request does. */
        if (((struct ClipboardHandle *)iff->iff_Stream)->cbh_Req.io_Error)
            done = FALSE;
        CloseClipboard((struct ClipboardHandle *)iff->iff_Stream);
    }
    FreeIFF(iff);
    return done;
}

static void ClipProcess(void)
{
    struct MsgPort *port = &((struct Process *)FindTask(NULL))->pr_MsgPort;
    struct ClipJob *job;

    WaitPort(port);
    job = (struct ClipJob *)GetMsg(port);
    job->run(job->text, job->length);
    free(job->text);
    free(job);
    Forbid(); /* until this process is gone; with several processors that is
               * not enough, see docs/aros-bugs-and-limitations.md */
    AROS_ATOMIC_DEC(jobs);
}

BOOL RunLater(void (*run)(const char *text, ULONG length), const char *name, char *text, ULONG length)
{
    struct ClipJob *job = calloc(1, sizeof(*job));
    struct Process *process;

    if (job)
    {
        job->message.mn_Length = sizeof(*job);
        job->run    = run;
        job->text   = text;
        job->length = length;
        AROS_ATOMIC_INC(jobs);
        if ((process = CreateNewProcTags(NP_Entry, (IPTR)ClipProcess, NP_Name, (IPTR)name,
                                         NP_StackSize, 32768, TAG_DONE)))
        {
            PutMsg(&process->pr_MsgPort, &job->message);
            return TRUE;
        }
        AROS_ATOMIC_DEC(jobs);
    }
    free(job);
    return FALSE;
}

/* Who waits to hear of a copy. The list and what is in it change only under
 * Forbid(), as input.device adds to it and must not wait; telling is a semaphore,
 * which an object that leaves its window waits for. */
struct Answer
{
    struct MinNode    node;
    Class            *cl;
    Object           *object; /* NULL = it left */
    struct GadgetInfo ginfo;
    ClipDone         *done;
    char             *text;
    ULONG             length;
};

static struct MinList         answers;
static struct SignalSemaphore telling;

ULONG Characters(const char *text, ULONG length)
{
    ULONG i, count = 0;

    for (i = 0; i < length; i++)
        count += (text[i] & 0xc0) != 0x80;
    return count;
}

static void Copy(const char *job, ULONG size)
{
    struct Answer *answer = (struct Answer *)job;
    BOOL           done   = ClipText(answer->text, answer->length);

    ObtainSemaphore(&telling);
    Forbid();
    Remove((struct Node *)answer);
    Permit();
    if (answer->object)
        answer->done(answer->cl, answer->object, &answer->ginfo, done, Characters(answer->text, answer->length));
    ReleaseSemaphore(&telling);
    free(answer->text);
}

void ClipTextLater(Class *cl, Object *o, struct GadgetInfo *ginfo, ClipDone *done, char *text, ULONG length)
{
    struct Answer *answer = calloc(1, sizeof(*answer));

    if (answer)
    {
        answer->cl     = cl;
        answer->object = ginfo ? o : NULL;
        if (ginfo)
            answer->ginfo = *ginfo;
        answer->done   = done;
        answer->length = length;
        answer->text   = text;
        Forbid();
        AddTail((struct List *)&answers, (struct Node *)answer);
        Permit();
        if (RunLater(Copy, "Markdown copy", (char *)answer, sizeof(*answer)))
            return;
        Forbid();
        Remove((struct Node *)answer);
        Permit();
        free(answer);
    }
    free(text);
    done(cl, o, ginfo, FALSE, 0);
}

void ClipForget(Object *o)
{
    struct Answer *answer;

    ObtainSemaphore(&telling);
    Forbid();
    for (answer = (struct Answer *)answers.mlh_Head; answer->node.mln_Succ; answer = (struct Answer *)answer->node.mln_Succ)
        if (answer->object == o)
            answer->object = NULL;
    Permit();
    ReleaseSemaphore(&telling);
}

static int ClipInit(struct Library *base)
{
    NewList((struct List *)&answers);
    InitSemaphore(&telling);
    return TRUE;
}

ADD2INITLIB(ClipInit, 0)

/* The module stays while a copy or a link runs. */
static int ClipExpunge(struct Library *base)
{
    return !jobs;
}

ADD2EXPUNGELIB(ClipExpunge, 10)
