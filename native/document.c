/* Another document, for a relative link. */
#include <stdlib.h>
#include <string.h>

#include <datatypes/datatypes.h>
#include <datatypes/datatypesclass.h>
#include <dos/dosextens.h>

#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/datatypes.h>
#include <proto/utility.h>

#include "amdt_textrows.h"
#include "document.h"

void FullName(const char *name, char *path)
{
    path[0] = 0;
    if (!name || !name[0])
        return;
    if (!strchr(name, ':') &&
        !NameFromLock(((struct Process *)FindTask(NULL))->pr_CurrentDir, path, PATH_LENGTH))
        path[0] = 0;
    else if (!AddPart(path, name, PATH_LENGTH))
        path[0] = 0;
}

void FreeDocument(struct Document *document)
{
    if (document)
    {
        amdt_free(document->doc);
        FreeVec(document->buffer);
        free(document);
    }
}

static LONG Read1(BPTR file, struct Document *document)
{
    LONG size;

    if (Seek(file, 0, OFFSET_END) < 0 || (size = Seek(file, 0, OFFSET_BEGINNING)) < 0)
        return IoErr();
    if (!(document->buffer = AllocVec(size + 1, MEMF_PUBLIC)))
        return ERROR_NO_FREE_STORE;
    if (Read(file, document->buffer, size) != size)
        return IoErr() ? IoErr() : ERROR_SEEK_ERROR;
    document->buffer[size] = 10;
    document->length       = size;
    switch (amdt_text_parse(document->buffer, size, &document->doc))
    {
    case AMDT_OK:            return 0;
    case AMDT_OUT_OF_MEMORY: return ERROR_NO_FREE_STORE;
    case AMDT_LIMIT:         return ERROR_OBJECT_TOO_LARGE;
    default:                 return DTERROR_INVALID_DATA;
    }
}

struct Document *LoadDocument(const char *path, LONG *error)
{
    struct Process  *process = (struct Process *)FindTask(NULL);
    APTR             window  = process->pr_WindowPtr;
    struct Document *document = NULL;
    struct DataType *type;
    BPTR             lock, file = BNULL;

    process->pr_WindowPtr = (APTR)-1;
    *error = 0;
    if (!(lock = Lock(path, SHARED_LOCK)))
        *error = IoErr();
    else
    {
        if (!(type = ObtainDataTypeA(DTST_FILE, (APTR)lock, NULL)))
            *error = IoErr();
        else
        {
            if (!Stricmp(type->dtn_Header->dth_BaseName, "markdown") && !(file = OpenFromLock(lock)))
                *error = IoErr();
            else if (file)
                lock = BNULL; /* the file has it now */
            ReleaseDataType(type);
        }
        UnLock(lock);
    }
    if (file)
    {
        if (!(document = calloc(1, sizeof(*document))))
            *error = ERROR_NO_FREE_STORE;
        else if ((*error = Read1(file, document)))
        {
            FreeDocument(document);
            document = NULL;
        }
        else
            strcpy(document->path, path);
        Close(file);
    }
    process->pr_WindowPtr = window;
    return document;
}
