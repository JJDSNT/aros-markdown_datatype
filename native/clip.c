/* Text to the clipboard and to IFF files. */
#include <stdlib.h>
#include <string.h>

#include <exec/memory.h>
#include <dos/dostags.h>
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
    free(text);
    return FALSE;
}

static void Copy(const char *text, ULONG length)
{
    ClipText(text, length);
}

void ClipTextLater(char *text, ULONG length)
{
    RunLater(Copy, "Markdown copy", text, length);
}

/* The module stays while a copy or a link runs. */
static int ClipExpunge(struct Library *base)
{
    return !jobs;
}

ADD2EXPUNGELIB(ClipExpunge, 10)
