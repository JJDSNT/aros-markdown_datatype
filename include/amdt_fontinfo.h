#ifndef AMDT_FONTINFO_H
#define AMDT_FONTINFO_H

/* What a font file offers, read from its small tables only (cmap, OS/2, head,
 * post, name and the table list), and the choice of installed families as
 * substitutes for one another. No graphics library, no file system: the
 * caller reads the bytes. */
#include "amdt.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Read length bytes at offset into buffer; nonzero when all were read. */
typedef int (*amdt_font_reader)(void *context, uint32_t offset, void *buffer, uint32_t length);

typedef struct { uint32_t first, last; } amdt_font_range;

typedef struct {
    char family[64];          /* typographic family, else family; ASCII */
    uint16_t weight;          /* 100..900 */
    uint8_t italic, fixed;    /* italic or oblique; fixed pitch */
    uint8_t layout;           /* has GSUB or GPOS: can shape complex scripts */
    uint32_t size;            /* of the file, bytes */
    amdt_font_range *ranges;  /* characters with a glyph, sorted, merged */
    uint32_t range_count;
} amdt_font_info;

/* A TrueType or OpenType file (not a collection). AMDT_INVALID_ARGUMENT for
 * anything else. Free with amdt_font_info_clear. */
amdt_status amdt_font_info_read(amdt_font_reader read, void *context, uint32_t size,
                                amdt_font_info *out);
void amdt_font_info_clear(amdt_font_info *info);
int amdt_font_info_covers(const amdt_font_info *info, uint32_t codepoint);

enum { AMDT_FONT_REGULAR, AMDT_FONT_BOLD, AMDT_FONT_ITALIC, AMDT_FONT_BOLD_ITALIC, AMDT_FONT_FACES };
#define AMDT_FONT_NONE UINT32_MAX

/* Faces of one family by style, as indexes into the infos; AMDT_FONT_NONE
 * where it has none. A family always has a regular face. */
typedef struct { uint32_t face[AMDT_FONT_FACES]; } amdt_font_family;

/* Group the files into families, in the order of first appearance. */
amdt_status amdt_font_families(const amdt_font_info *infos, uint32_t count,
                               amdt_font_family **out, uint32_t *family_count);

/* The distinct characters of UTF-8 text that need a glyph and that covered()
 * says the primary faces lack, sorted. Controls, format characters and
 * variation selectors need none. Invalid bytes are skipped. */
amdt_status amdt_font_needed(const char *utf8, size_t length,
                             int (*covered)(void *context, uint32_t codepoint), void *context,
                             uint32_t **out, uint32_t *count);

/* Up to limit families, best first, that together cover most of needed: each
 * time the one that covers most of what is still missing; on a tie the one
 * that can shape, then with more faces, then the smaller files, then the
 * earlier. Families that add nothing are not chosen. skip names a family not
 * to choose (the primary), or AMDT_FONT_NONE. */
uint32_t amdt_font_choose(const amdt_font_info *infos, const amdt_font_family *families,
                          uint32_t family_count, uint32_t skip, const uint32_t *needed,
                          uint32_t needed_count, uint32_t limit, uint32_t *chosen);

/* The family with this name, case ignored, or AMDT_FONT_NONE. */
uint32_t amdt_font_family_named(const amdt_font_info *infos, const amdt_font_family *families,
                                uint32_t family_count, const char *name);

#ifdef __cplusplus
}
#endif
#endif
