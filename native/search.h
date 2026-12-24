#ifndef MARKDOWN_SEARCH_H
#define MARKDOWN_SEARCH_H

#include <exec/types.h>
#include <intuition/intuition.h>

/* Asks for the text to look for, in a small window over that one. On a process
 * of its own: it waits for the user. Ctrl-C ends it, Ctrl-F brings it to the
 * front. Returns 1 for the next place, -1 for the previous one, 0 for none and
 * then leaves the text as it was. */
LONG AskSearch(struct Window *over, char *text, ULONG size);

#endif
