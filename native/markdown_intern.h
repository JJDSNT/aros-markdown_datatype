#ifndef MARKDOWN_INTERN_H
#define MARKDOWN_INTERN_H

#include <datatypes/textclass.h>

#include "amdt_textrows.h"
#include "view.h"
#include "document.h"
#include "picture.h"

/* For headers from before text.datatype 50.3. An older text.datatype does not
 * send it, and then copies the text of its lines, in ISO-8859-1. */
#ifndef TDTM_GETMARKED
#define TDTM_GETMARKED (DTM_Dummy + 0x90)
struct tdtGetMarked
{
    STACKED ULONG              MethodID;
    STACKED struct GadgetInfo *tgm_GInfo;
    STACKED struct Line       *tgm_FirstLine;
    STACKED ULONG              tgm_FirstPos;
    STACKED struct Line       *tgm_LastLine;
    STACKED ULONG              tgm_LastPos;
    STACKED STRPTR             tgm_Text;
    STACKED ULONG              tgm_TextLen;
    STACKED STRPTR             tgm_UTF8;
    STACKED ULONG              tgm_UTF8Len;
};
#endif

/* The nodes of one superclass line list, and the text they point to. */
struct MarkdownLines
{
    struct MarkdownLines *next;
    amdt_textrows         rows;
    amdt_textrows_options options;      /* that the rows were made with */
    UWORD                 advance[256];
    struct Line           line[];
};

#define TEXT_BACK 16 /* places kept for going back; the oldest is dropped */
#define TITLE_LENGTH 112
#define SEARCH_LENGTH 100
#define FOUND_PARTS 8 /* rows, or parts of them, that show what was found */
#define TEXT_DRAG 4  /* pixels that make a press a drag, as in the view */

/* A place of the text to go back to. */
struct TextPlace
{
    LONG  top, left;
    ULONG focus;
};

#define VISITS 16 /* documents to go back to */

/* A document that a link was followed out of, and how it was shown. */
struct Visit
{
    char                path[PATH_LENGTH];
    BOOL                rich;    /* history, else the rest */
    amdt_viewer_history history;
    ULONG               width, focus, block, backs;
    LONG                top, left;
    struct TextPlace    back[TEXT_BACK];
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
    /* Links when shown as text; held by si_Lock. */
    volatile ULONG        focus;   /* link node shown with the keys, AMDT_NONE = none; also
                                    * read without the lock, to choose the path of a drawing */
    ULONG                 linking; /* link node a press began on, AMDT_NONE = none or dragged */
    WORD                  press_x, press_y;
    struct TextPlace      back[TEXT_BACK];
    ULONG                 backs;   /* places to go back to */
    /* Search. When shown as text, what was found is drawn as marked. */
    char                  search[SEARCH_LENGTH]; /* ISO-8859-1, "" = none yet */
    volatile BOOL         beeping;   /* the process that does it runs */
    volatile BOOL         searching; /* the window that asks is open, or opens */
    volatile BOOL         leaving;   /* it must close: the object leaves its window */
    struct Task *volatile searcher;  /* its process, once that runs */
    amdt_selection        found;     /* the last one, while it is marked */
    amdt_textpart         part[FOUND_PARTS];
    ULONG                 parts;     /* 0 = nothing marked */
    /* Links to other documents. The process that opens one hands it over in
     * DTM_TRIGGER; the next layout shows it in place of this one. */
    char                  path[PATH_LENGTH]; /* of doc, "" = not from a file */
    BOOL                  moved;     /* doc is not the one the object was made for */
    volatile BOOL         opening;
    struct Task *volatile opener;    /* the process, once that runs */
    struct OpenJob       *arrived;   /* what it hands over */
    struct Document      *next;      /* waiting for the layout */
    ULONG                 heading;   /* to show of it, AMDT_NONE = has none of that name */
    BOOL                  returning; /* to the last visit */
    struct Visit         *visit[VISITS];
    ULONG                 visits;
    struct Document      *left;      /* replaced while being read */
    /* Local pictures of doc, shown by the layouts that follow their loading. */
    struct Pictures      *pictures;  /* NULL = none, or not looked for yet */
    BOOL                  looked;    /* for them */
    const amdt_pictures  *depicted;  /* those that the view shows */
    volatile BOOL         loading;   /* the process that loads them runs */
    volatile LONG         loaders;   /* it, and those of documents that went */
    /* What the window title tells; see Say(). */
    ULONG                 told;    /* the target it names, 0 = none */
    volatile BOOL         message; /* it tells what happened, until the user goes on */
    ULONG                 missing; /* characters the last layout could not show */
    char                  title[TITLE_LENGTH];
};

#endif
