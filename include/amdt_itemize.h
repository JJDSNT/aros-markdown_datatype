#ifndef AMDT_ITEMIZE_H
#define AMDT_ITEMIZE_H
#include "amdt.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Optional LTR script-itemization proof using HarfBuzz script properties
 * and the pinned Unicode grapheme adapter. Not a UAX #9 bidi algorithm.
 * This deliberately limited profile accepts Latin, Greek, Cyrillic,
 * Devanagari, Han, Hiragana and Katakana with a restricted neutral set.
 * Items are contiguous semantic UTF-8 byte ranges, always ending at EGC
 * boundaries, and never carry an independently selectable combining mark.
 * Common characters inherit the preceding script (leading ones use the
 * first strong script); paired punctuation/Script_Extensions are future work.
 */
#define AMDT_ITEM_LIMIT 1024u
typedef struct { uint32_t offset,length; } amdt_script_item;
typedef struct {
    amdt_script_item *items;
    unsigned char *boundaries; /* owned per-byte amdt_unicode boundary flags */
    uint32_t count;
    int cjk;
} amdt_script_items;

/* Nonempty, <=64 KiB. On failure out is empty, no partial result.
 * Free success with amdt_script_items_free. Unknown/unsupported scripts,
 * mixed explicit scripts within one EGC and ambiguous neutrals fail. */
amdt_status amdt_itemize_ltr(const char *utf8,size_t length,amdt_script_items *out);
void amdt_script_items_free(amdt_script_items *items);
#ifdef __cplusplus
}
#endif
#endif
