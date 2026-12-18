#include "amdt_unicode.h"
#include "linebreak.h"
#include "graphemebreak.h"
#include <stdlib.h>
#include <string.h>

static int valid_utf8(const unsigned char *s,size_t n)
{
    size_t i=0,j;
    while(i<n) {
        uint32_t cp=s[i];
        size_t len;
        if(cp<0x80) { ++i; continue; }
        if(cp>=0xc2 && cp<=0xdf) { len=2; cp&=31u; }
        else if(cp>=0xe0 && cp<=0xef) { len=3; cp&=15u; }
        else if(cp>=0xf0 && cp<=0xf4) { len=4; cp&=7u; }
        else return 0;
        if(len>n-i) return 0;
        for(j=1;j<len;++j) {
            if((s[i+j]&0xc0u)!=0x80u) return 0;
            cp=(cp<<6)|(s[i+j]&63u);
        }
        if((len==3 && cp<0x800) || (len==4 && cp<0x10000) ||
           (cp>=0xd800 && cp<=0xdfff) || cp>0x10ffff) return 0;
        i+=len;
    }
    return 1;
}

amdt_status amdt_unicode_boundaries(const char *s,size_t n,unsigned char *flags,size_t cap)
{
    char *graph;
    size_t i;
    if((!s && n) || (!flags && n)) return AMDT_INVALID_ARGUMENT;
    if(n>AMDT_UNICODE_SPAN_LIMIT || cap<n) return AMDT_LIMIT;
    if(!n) return AMDT_OK;
    if(!valid_utf8((const unsigned char *)s,n)) return AMDT_INVALID_UTF8;
    graph=malloc(n);
    if(!graph) return AMDT_OUT_OF_MEMORY;
    /* Both pinned providers use compatibility no-op initializers; no per-call
     * mutable global initialization. Both routines write byte-index maps. */
    set_linebreaks_utf8((const utf8_t *)s,n,NULL,(char *)flags);
    set_graphemebreaks_utf8((const utf8_t *)s,n,NULL,graph);
    for(i=0;i<n;++i) {
        unsigned char lb=flags[i],f=0;
        if(graph[i]==GRAPHEMEBREAK_BREAK) {
            f=AMDT_U_GRAPHEME;
            if(lb==LINEBREAK_MUSTBREAK) f|=AMDT_U_HARD;
            if(i+1<n && lb==LINEBREAK_ALLOWBREAK) f|=AMDT_U_SOFT;
        }
        if(i+1==n) f|=AMDT_U_END;
        flags[i]=f;
    }
    free(graph); return AMDT_OK;
}
