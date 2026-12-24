#ifndef MARKDOWN_DOCUMENT_H
#define MARKDOWN_DOCUMENT_H

#include <exec/types.h>
#include "amdt.h"

#define PATH_LENGTH 512

/* A document read from a file. */
struct Document
{
    struct Document *next;
    amdt_document   *doc;
    STRPTR           buffer; /* the source as text.datatype keeps it: AllocVec(), a line end behind it */
    ULONG            length;
    char             path[PATH_LENGTH]; /* "Volume:drawer/file" */
};

/* The full name of what a program on this process calls `name`; "" if that is
 * no file, or too long. */
void FullName(const char *name, char *path);
/* NULL: *error is a DOS or DataTypes error, or 0 for a file that is no
 * Markdown. Does not ask for a volume that is not there. DOS calls: not on
 * input.device. */
struct Document *LoadDocument(const char *path, LONG *error);
void FreeDocument(struct Document *document);

#endif
