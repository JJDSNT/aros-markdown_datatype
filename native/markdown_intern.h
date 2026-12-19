#ifndef MARKDOWN_INTERN_H
#define MARKDOWN_INTERN_H

#include "amdt_textrows.h"

struct MarkdownData
{
    amdt_document *doc;  /* parsed once, in OM_NEW */
    struct Line   *lines; /* storage of the nodes in the superclass line list */
    amdt_textrows  rows;  /* their text */
    ULONG          width; /* wrap width of the current lines, 0 = none yet */
};

#endif
