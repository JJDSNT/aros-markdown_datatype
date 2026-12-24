#ifndef MARKDOWN_PICTURE_H
#define MARKDOWN_PICTURE_H

#include <exec/types.h>
#include "amdt_picture.h"

/* The local pictures of one document, decoded by the picture DataTypes. One
 * process loads them, one after another; what is ready is shown, and the
 * others are alternative texts. */
struct Pictures;

/* NULL: the document has no image that a file could give, or memory is short.
 * path: the full name of the document. widest: no picture is kept wider. */
struct Pictures *NewPictures(const amdt_document *doc, const char *path, ULONG widest);
void FreePictures(struct Pictures *pictures);
BOOL PicturesLeft(const struct Pictures *pictures);
/* Loads the next one. DOS calls: on a process. `stop` ends the reading between
 * two rows, and the picture is then still to be loaded. */
void LoadPicture(struct Pictures *pictures, const volatile BOOL *stop);
/* The number of those to show, and of files that had none, up to the last one
 * to show: grows when there is something new. */
ULONG PicturesReady(const struct Pictures *pictures);
/* For a page: what is ready, with one address as long as that does not change;
 * NULL = nothing. used: what the page shown now has, or NULL; it stays valid.
 * The caller holds the object's si_Lock. */
const amdt_pictures *PicturesFor(struct Pictures *pictures, const amdt_pictures *used);

#endif
