#ifndef MARKDOWN_INTERN_H
#define MARKDOWN_INTERN_H

#include <datatypes/textclass.h>

#include "amdt_textrows.h"
#include "view.h"

/* The nodes of one superclass line list, and the text they point to. */
struct MarkdownLines
{
    struct MarkdownLines *next;
    amdt_textrows         rows;
    struct Line           line[];
};

struct MarkdownData
{
    struct MarkdownView  *view;    /* NULL = shown as text by the superclass */
    amdt_document        *doc;     /* parsed once, in OM_NEW */
    struct MarkdownLines *lines;   /* in the superclass list, NULL = none yet */
    struct MarkdownLines *retired; /* replaced while being read */
    ULONG                 readers; /* copy, write and print calls running */
    ULONG                 width;   /* wrap width of the current lines */
    BOOL                  failed;  /* the view could not draw: next layout is text */
    BOOL                  rich;    /* the last finished layout made a view; the only one of
                                    * these that is read without si_Lock, to choose the path */
    volatile ULONG        missed;  /* drawings refused as si_Lock was taken; only grows */
    volatile ULONG        answered; /* the value of missed that a new drawing was asked for */
    BOOL                  pressed; /* a selection gesture runs */
    BOOL                  active;  /* GM_GOACTIVE was for the view, not for the superclass */
    ULONG                 secs, micros; /* last press, for double clicks */
};

#endif
