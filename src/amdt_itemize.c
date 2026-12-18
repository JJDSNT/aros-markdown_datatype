#include "amdt_itemize.h"
#include "amdt_unicode.h"
#include <hb.h>
#include <stdlib.h>
#include <string.h>

void amdt_script_items_free(amdt_script_items *items)
{
    if(!items) return;
    free(items->items); free(items->boundaries); memset(items,0,sizeof(*items));
}

static int cjk(hb_script_t script)
{
    return script==HB_SCRIPT_HAN || script==HB_SCRIPT_HIRAGANA ||
           script==HB_SCRIPT_KATAKANA;
}
static int supported(hb_script_t script)
{
    return cjk(script) || script==HB_SCRIPT_LATIN || script==HB_SCRIPT_GREEK ||
           script==HB_SCRIPT_CYRILLIC || script==HB_SCRIPT_DEVANAGARI;
}

/* Explicit profile, NOT a Unicode Bidi_Class or Script_Extensions table.
 * Only known neutral punctuation is accepted in the mixed-script path.
 * Arbitrary Common characters may have RTL bidi classes; do not assume
 * Common means LTR. More complete resolution needs a real UCD/bidi engine. */
static int neutral(uint32_t cp)
{
    if(cp>=0x20 && cp<=0x7e) return 1;
    switch(cp) {
    case 0x00a0: case 0x00b7: case 0x2013: case 0x2014:
    case 0x2018: case 0x2019: case 0x201c: case 0x201d:
    case 0x2026: case 0x3000: case 0x3001: case 0x3002:
    case 0x3008: case 0x3009: case 0x300a: case 0x300b:
    case 0x300c: case 0x300d: case 0x300e: case 0x300f:
    case 0x3010: case 0x3011: case 0x3014: case 0x3015:
    case 0x30fb: case 0x30fc:
    case 0xff01: case 0xff08: case 0xff09: case 0xff0c:
    case 0xff0e: case 0xff1a: case 0xff1b: case 0xff1f: return 1;
    default: return 0;
    }
}

static int mark(hb_unicode_general_category_t cat)
{
    return cat==HB_UNICODE_GENERAL_CATEGORY_NON_SPACING_MARK ||
           cat==HB_UNICODE_GENERAL_CATEGORY_SPACING_MARK ||
           cat==HB_UNICODE_GENERAL_CATEGORY_ENCLOSING_MARK;
}

/* UTF-8 has already been validated by the boundary adapter. */
static uint32_t scalar(const char *s,size_t *i)
{
    const unsigned char *p=(const unsigned char *)s+*i;
    uint32_t cp=p[0];
    unsigned len=1,j;
    if(cp>=0xc0 && cp<0xe0) { len=2; cp&=31u; }
    else if(cp>=0xe0 && cp<0xf0) { len=3; cp&=15u; }
    else if(cp>=0xf0) { len=4; cp&=7u; }
    for(j=1;j<len;++j) cp=(cp<<6)|(p[j]&63u);
    *i+=len; return cp;
}

amdt_status amdt_itemize_ltr(const char *s,size_t n,amdt_script_items *out)
{
    unsigned char *flags=NULL;
    amdt_script_items result={0};
    hb_unicode_funcs_t *u=hb_unicode_funcs_get_default();
    hb_script_t current=HB_SCRIPT_INVALID;
    size_t i=0,start,run_start=0;
    uint32_t cap;
    amdt_status status=AMDT_OK;
    if(!out) return AMDT_INVALID_ARGUMENT;
    memset(out,0,sizeof(*out));
    if(!s || !n) return AMDT_INVALID_ARGUMENT;
    if(n>AMDT_UNICODE_SPAN_LIMIT) return AMDT_LIMIT;
    flags=malloc(n);
    if(!flags) return AMDT_OUT_OF_MEMORY;
    status=amdt_unicode_boundaries(s,n,flags,n);
    if(status!=AMDT_OK) goto done;
    cap=n<AMDT_ITEM_LIMIT?(uint32_t)n:AMDT_ITEM_LIMIT;
    result.items=malloc((size_t)cap*sizeof(*result.items));
    if(!result.items) { status=AMDT_OUT_OF_MEMORY; goto done; }
    while(i<n) {
        hb_script_t script=HB_SCRIPT_INVALID;
        int has_base=0;
        start=i;
        do {
            uint32_t cp=scalar(s,&i);
            hb_script_t sc=hb_unicode_script(u,cp);
            hb_unicode_general_category_t cat=hb_unicode_general_category(u,cp);
            if(cat==HB_UNICODE_GENERAL_CATEGORY_FORMAT ||
               cat==HB_UNICODE_GENERAL_CATEGORY_CONTROL ||
               cat==HB_UNICODE_GENERAL_CATEGORY_LINE_SEPARATOR ||
               cat==HB_UNICODE_GENERAL_CATEGORY_PARAGRAPH_SEPARATOR) {
                status=AMDT_RENDER_ERROR; goto done;
            }
            if(sc==HB_SCRIPT_COMMON || sc==HB_SCRIPT_INHERITED) {
                /* Only admit inherited combining marks after a base in
                 * this EGC, never invisible directional/format controls. */
                if(!(has_base && mark(cat)) && !neutral(cp)) {
                    status=AMDT_RENDER_ERROR; goto done;
                }
                if(neutral(cp)) has_base=1;
            } else {
                if(!supported(sc) ||
                   (script!=HB_SCRIPT_INVALID && script!=sc)) {
                    status=AMDT_RENDER_ERROR; goto done;
                }
                if(mark(cat) && !has_base) { status=AMDT_RENDER_ERROR; goto done; }
                if(!mark(cat)) has_base=1;
                script=sc;
            }
        } while(i<n && !(flags[i-1]&AMDT_U_GRAPHEME));
        if(script==HB_SCRIPT_INVALID) continue;
        result.cjk|=cjk(script);
        if(current!=HB_SCRIPT_INVALID && script!=current) {
            if(result.count==cap) { status=AMDT_LIMIT; goto done; }
            result.items[result.count++]=(amdt_script_item){(uint32_t)run_start,(uint32_t)(start-run_start)};
            run_start=start;
        }
        current=script;
    }
    if(result.count==cap) { status=AMDT_LIMIT; goto done; }
    result.items[result.count++]=(amdt_script_item){(uint32_t)run_start,(uint32_t)(n-run_start)};
    result.boundaries=flags; flags=NULL;
    *out=result; memset(&result,0,sizeof(result));
done:
    free(flags); amdt_script_items_free(&result); return status;
}
