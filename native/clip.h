#ifndef MARKDOWN_CLIP_H
#define MARKDOWN_CLIP_H

#include <dos/dos.h>
#include <exec/types.h>

/* UTF-8 text as IFF FTXT: a CHRS chunk in ISO-8859-1 for every reader, and a
 * UTF8 chunk with the text as it is. */
BOOL WriteText(BPTR file, const char *text, ULONG length);
BOOL ClipText(const char *text, ULONG length);
/* Runs `run` on a process of its own, which then frees the malloc()ed text.
 * FALSE: it did not start, and the text is freed. The module stays while one
 * runs. */
BOOL RunLater(void (*run)(const char *text, ULONG length), const char *name, char *text, ULONG length);
/* On a process of its own, as on input.device the clipboard must not be
 * waited for. Takes the malloc()ed text. */
void ClipTextLater(char *text, ULONG length);

#endif
