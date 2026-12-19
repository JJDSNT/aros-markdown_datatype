#ifndef AMDT_UNICODE_H
#define AMDT_UNICODE_H
#include "amdt.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Optional libunibreak-backed boundary analysis. No AROS or graphics
 * dependency. One flag byte for each input byte, describing the boundary
 * AFTER it; interior UTF-8 bytes never have flags. The final scalar has
 * GRAPHEME and END, never a synthetic soft break. The provider may also
 * set HARD at END (synthetic end-of-text); consumers distinguish an
 * actual mandatory separator from that sentinel. */
enum {
    AMDT_U_GRAPHEME=1u, AMDT_U_SOFT=2u, AMDT_U_HARD=4u, AMDT_U_END=8u
};
#define AMDT_UNICODE_SPAN_LIMIT AMDT_SPAN_LIMIT
/* Caller supplies a non-overlapping output of at least length bytes.
 * Empty input is valid, no output; invalid UTF-8, excessive length,
 * inadequate capacity or allocation failure are reported. Soft break
 * requires both UAX#14 opportunity and UAX#29 grapheme boundary. */
amdt_status amdt_unicode_boundaries(const char *utf8,size_t length,
                                    unsigned char *flags,size_t capacity);
#ifdef __cplusplus
}
#endif
#endif
