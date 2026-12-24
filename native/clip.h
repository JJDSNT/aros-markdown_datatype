#ifndef MARKDOWN_CLIP_H
#define MARKDOWN_CLIP_H

#include <dos/dos.h>
#include <exec/types.h>
#include <intuition/cghooks.h>
#include <intuition/classes.h>

/* TRUE only when all of it was accepted.
 * UTF-8 text as IFF FTXT: a CHRS chunk in ISO-8859-1 for every reader, and a
 * UTF8 chunk with the text as it is. */
BOOL WriteText(BPTR file, const char *text, ULONG length);
BOOL ClipText(const char *text, ULONG length);
/* Runs `run` on a process of its own, which then frees the malloc()ed text.
 * FALSE: it did not start, and the text is still the caller's. The module stays while one
 * runs. */
BOOL RunLater(void (*run)(const char *text, ULONG length), const char *name, char *text, ULONG length);
/* Told when the clipboard has the text, or refused it. */
typedef void ClipDone(Class *cl, Object *o, struct GadgetInfo *ginfo, BOOL done, ULONG characters);
/* On a process of its own, as on input.device the clipboard must not be
 * waited for. Takes the malloc()ed text. `done` runs on that process, and not
 * once ClipForget() was called, which waits if it is running: so on the way
 * out of the window, never on input.device. */
void ClipTextLater(Class *cl, Object *o, struct GadgetInfo *ginfo, ClipDone *done, char *text, ULONG length);
void ClipForget(Object *o);
ULONG Characters(const char *text, ULONG length); /* of UTF-8 */

#endif
