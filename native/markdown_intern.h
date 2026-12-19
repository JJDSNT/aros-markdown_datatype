#ifndef MARKDOWN_INTERN_H
#define MARKDOWN_INTERN_H

#include <datatypes/textclass.h>

#include "amdt_textrows.h"

/* The nodes of one superclass line list, and the text they point to. */
struct MarkdownLines
{
    struct MarkdownLines *next;
    amdt_textrows         rows;
    struct Line           line[];
};

struct MarkdownData
{
    amdt_document        *doc;     /* parsed once, in OM_NEW */
    struct MarkdownLines *lines;   /* in the superclass list, NULL = none yet */
    struct MarkdownLines *retired; /* replaced while being read */
    ULONG                 readers; /* copy, write and print calls running */
    ULONG                 width;   /* wrap width of the current lines */
};

#endif
