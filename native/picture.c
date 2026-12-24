/* Local pictures through the picture DataTypes of the system. */
#include <stdlib.h>
#include <string.h>

#include <datatypes/datatypes.h>
#include <datatypes/pictureclass.h>
#include <dos/dosextens.h>
#include <exec/memory.h>

#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/datatypes.h>
#include <proto/intuition.h>

#include "document.h"
#include "picture.h"

/* A file, and the picture in it, may take so much; and neither more than a
 * third of the memory that is free. What is kept is no wider than the screen. */
#define LARGEST_FILE    (16UL * 1024 * 1024)
#define LARGEST_PICTURE (16UL * 1024 * 1024) /* pixels */

/* One file; several images can show it. */
struct Picture
{
    char       *path, *other; /* with the letters in UTF-8, in ISO-8859-1 or NULL */
    ULONG       width, height; /* of the file's picture, 0 = none */
    amdt_pixels kept;
};

struct Shows
{
    ULONG node, picture;
};

/* What one page sees. */
struct Shown
{
    amdt_pictures    ask; /* first */
    struct Pictures *all;
    ULONG            ready;
};

struct Pictures
{
    struct Shown    shown[2]; /* that of the page now, and of the next one */
    ULONG           images, count;
    struct Shows   *image;   /* by node */
    struct Picture *picture;
    ULONG           loaded;  /* of the process; it writes only behind `ready` */
    volatile ULONG  ready;   /* the first ones, up to the last that can be shown */
    ULONG           widest;
};

static const struct Picture *PictureOf(const struct Shown *shown, ULONG node)
{
    const struct Pictures *all = shown->all;
    ULONG                  lo = 0, hi = all->images;

    while (lo < hi)
    {
        ULONG mid = lo + (hi - lo) / 2;

        if (all->image[mid].node < node)
            lo = mid + 1;
        else
            hi = mid;
    }
    if (lo == all->images || all->image[lo].node != node || all->image[lo].picture >= shown->ready ||
        !all->picture[all->image[lo].picture].width)
        return NULL;
    return &all->picture[all->image[lo].picture];
}

static int Size(void *context, uint32_t image, uint32_t *width, uint32_t *height)
{
    const struct Picture *picture = PictureOf(context, image);

    if (!picture)
        return 0;
    *width  = picture->width;
    *height = picture->height;
    return 1;
}

static void Row(void *context, uint32_t image, uint32_t width, uint32_t height, uint32_t y, uint32_t *out)
{
    const struct Picture *picture = PictureOf(context, image);

    if (picture)
        amdt_picture_row(&picture->kept, width, height, y, out);
}

struct Pictures *NewPictures(const amdt_document *doc, const char *path, ULONG widest)
{
    struct Pictures *all;
    ULONG            nodes = amdt_node_count(doc), n = 0, i, k;
    char             name[PATH_LENGTH], other[PATH_LENGTH];

    if (!path[0])
        return NULL;
    for (i = 0; i < nodes; i++)
        n += amdt_get_node(doc, i)->kind == AMDT_IMAGE;
    if (!n || !(all = calloc(1, sizeof(*all))))
        return NULL;
    all->widest  = widest;
    all->image   = calloc(n, sizeof(*all->image));
    all->picture = calloc(n, sizeof(*all->picture));
    for (i = 0; i < 2; i++)
    {
        all->shown[i].ask.context = &all->shown[i];
        all->shown[i].ask.size    = Size;
        all->shown[i].ask.row     = Row;
        all->shown[i].all         = all;
    }
    for (i = 0; i < nodes && all->image && all->picture; i++)
    {
        amdt_navigation from;
        amdt_view       fragment;

        if (amdt_get_node(doc, i)->kind != AMDT_IMAGE || amdt_picture_navigation(doc, i, &from) != AMDT_OK ||
            amdt_action_path(&from, path, FALSE, name, sizeof(name), &fragment) != AMDT_OK)
            continue;
        for (k = all->count; k-- && strcmp(all->picture[k].path, name);) {}
        if (k == (ULONG)-1)
        {
            struct Picture *picture = &all->picture[all->count];

            if (!(picture->path = strdup(name)))
                break;
            if (amdt_action_path(&from, path, TRUE, other, sizeof(other), &fragment) == AMDT_OK && strcmp(name, other))
                picture->other = strdup(other);
            k = all->count++;
        }
        all->image[all->images].node      = i;
        all->image[all->images++].picture = k;
    }
    if (!all->images)
    {
        FreePictures(all);
        return NULL;
    }
    return all;
}

void FreePictures(struct Pictures *all)
{
    ULONG i;

    if (!all)
        return;
    for (i = 0; i < all->count; i++)
    {
        free(all->picture[i].path);
        free(all->picture[i].other);
        FreeVec((APTR)all->picture[i].kept.pixels);
    }
    free(all->picture);
    free(all->image);
    free(all);
}

/* 0: too much. */
static BOOL Fits(ULONG width, ULONG height)
{
    return width && height && width <= AMDT_PICTURE_SIDE && height <= AMDT_PICTURE_SIDE &&
           width <= LARGEST_PICTURE / height && width * height <= AvailMem(MEMF_ANY) / 3 / 4;
}

/* Looks at a file before a decoder does. Formats whose size is not told here
 * are left to the limit of the file. */
static BOOL Worth(CONST_STRPTR path)
{
    BPTR     file = Open(path, MODE_OLDFILE);
    UBYTE   *head;
    LONG     size, got;
    uint32_t width, height;
    BOOL     good = FALSE;

    if (!file)
        return FALSE;
    if (Seek(file, 0, OFFSET_END) >= 0 && (size = Seek(file, 0, OFFSET_BEGINNING)) > 0 &&
        (ULONG)size <= LARGEST_FILE && (ULONG)size <= AvailMem(MEMF_ANY) / 3 &&
        (head = AllocVec(AMDT_PICTURE_HEAD, MEMF_ANY)))
    {
        got  = Read(file, head, AMDT_PICTURE_HEAD);
        good = got > 0 && (!amdt_picture_peek(head, got, &width, &height) || Fits(width, height));
        FreeVec(head);
    }
    Close(file);
    return good;
}

/* One row of the decoded picture, premultiplied. */
static BOOL ReadRow(Object *o, const struct BitMapHeader *head, ULONG y, ULONG width, UBYTE *bytes, uint32_t *out)
{
    struct pdtBlitPixelArray read;
    ULONG                    x;

    memset(&read, 0, sizeof(read));
    read.MethodID           = PDTM_READPIXELARRAY;
    read.pbpa_PixelData     = bytes;
    read.pbpa_PixelFormat   = PBPAFMT_ARGB;
    read.pbpa_PixelArrayMod = width * 4;
    read.pbpa_Top           = y;
    read.pbpa_Width         = width;
    read.pbpa_Height        = 1;
    if (!DoMethodA(o, (Msg)&read))
        return FALSE;
    for (x = 0; x < width; x++)
    {
        const UBYTE *p = bytes + 4 * x;
        ULONG        a = p[0];

        out[x] = a == 255 ? 0xff000000UL | (ULONG)p[1] << 16 | (ULONG)p[2] << 8 | p[3] :
                 a << 24 | (p[1] * a + 127) / 255 << 16 | (p[2] * a + 127) / 255 << 8 | (p[3] * a + 127) / 255;
    }
    if (head->bmh_Masking == mskHasTransparentColor)
    {
        /* Only given for pictures of up to 256 colours. */
        read.pbpa_PixelFormat   = PBPAFMT_LUT8;
        read.pbpa_PixelArrayMod = width;
        if (DoMethodA(o, (Msg)&read))
            for (x = 0; x < width; x++)
                if (bytes[x] == head->bmh_Transparent)
                    out[x] = 0;
    }
    return TRUE;
}

static BOOL Keep(Object *o, struct Picture *picture, ULONG widest, const volatile BOOL *stop)
{
    struct BitMapHeader *head = NULL;
    ULONG                width, height, w, h, y, rows;
    UBYTE               *bytes = NULL;
    uint32_t            *band = NULL, *kept = NULL;
    BOOL                 good = FALSE;

    if (GetDTAttrs(o, PDTA_BitMapHeader, (IPTR)&head, TAG_DONE) != 1 || !head)
        return FALSE;
    width  = head->bmh_Width;
    height = head->bmh_Height;
    if (!width || !height || width > AMDT_PICTURE_SIDE || height > AMDT_PICTURE_SIDE)
        return FALSE;
    w = width > widest ? widest : width;
    h = w == width ? height : ((unsigned long long)height * w + width / 2) / width;
    if (!h)
        h = 1;
    rows = (height + h - 1) / h; /* of the picture, for one that is kept */
    if (w * h * 4 <= AvailMem(MEMF_ANY) / 3 && (kept = AllocVec(w * h * 4, MEMF_ANY)) &&
        (bytes = AllocVec(width * 4, MEMF_ANY)) && (band = AllocVec(rows * width * 4, MEMF_ANY)))
        for (good = TRUE, y = 0; good && y < h; y++)
        {
            ULONG       from = (unsigned long long)y * height / h, to = (unsigned long long)(y + 1) * height / h, k;
            amdt_pixels part = { width, to - from, band };

            for (k = from; good && k < to; k++)
                good = !*stop && ReadRow(o, head, k, width, bytes, band + (k - from) * width);
            if (good)
                amdt_picture_row(&part, w, 1, 0, kept + y * w);
        }
    FreeVec(band);
    FreeVec(bytes);
    if (!good)
    {
        FreeVec(kept);
        return FALSE;
    }
    picture->kept   = (amdt_pixels){ w, h, kept };
    picture->width  = width;
    picture->height = height;
    return TRUE;
}

BOOL PicturesLeft(const struct Pictures *all)
{
    return all->loaded < all->count;
}

ULONG PicturesReady(const struct Pictures *all)
{
    return all->ready;
}

void LoadPicture(struct Pictures *all, const volatile BOOL *stop)
{
    struct Process *process = (struct Process *)FindTask(NULL);
    APTR            window  = process->pr_WindowPtr;
    struct Picture *picture = &all->picture[all->loaded];
    CONST_STRPTR    path;
    Object         *o;
    BOOL            good = FALSE;

    process->pr_WindowPtr = (APTR)-1;
    path = picture->path;
    if (!Worth(path) && (!(path = picture->other) || !Worth(path)))
        path = NULL;
    if (path && !*stop &&
        (o = NewDTObject((APTR)path, DTA_SourceType, DTST_FILE, DTA_GroupID, GID_PICTURE,
                         PDTA_DestMode, PMODE_V43, PDTA_Remap, FALSE, TAG_DONE)))
    {
        good = Keep(o, picture, all->widest, stop);
        DisposeDTObject(o);
    }
    process->pr_WindowPtr = window;
    if (*stop && !good)
        return;
    all->loaded++;
    if (good)
    {
        __sync_synchronize(); /* the picture before the number */
        all->ready = all->loaded;
    }
}

const amdt_pictures *PicturesFor(struct Pictures *all, const amdt_pictures *used)
{
    struct Shown *now = used == &all->shown[0].ask ? &all->shown[0] : used == &all->shown[1].ask ? &all->shown[1] : NULL;
    struct Shown *next = now == &all->shown[0] ? &all->shown[1] : &all->shown[0];

    ULONG         ready = all->ready;

    __sync_synchronize();
    if (now && now->ready == ready)
        return used;
    if (!ready)
        return NULL;
    next->ready = ready;
    return &next->ask;
}
