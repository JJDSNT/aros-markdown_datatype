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

/* Bytes of a letter or digit of plain Latin text at i, 0 for anything else. */
static size_t plain(const unsigned char *s,size_t n,size_t i)
{
    unsigned char c=s[i];
    if(c<0x80) return (unsigned)(c-'0')<10u || (unsigned)((c|32u)-'a')<26u;
    if(c==0xc3 && i+1<n) return s[i+1]!=0x97 && s[i+1]!=0xb7?2:0; /* not the signs x and : */
    return (c==0xc4 || c==0xc5) && i+1<n?2:0; /* Latin Extended-A */
}
static int separator(unsigned char c) { return c=='.' || c==',' || c==':' || c==';'; }
static void provider(const unsigned char *s,size_t n,unsigned char *flags,char *graph)
{
    size_t i;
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
        flags[i]=f;
    }
}
/* A line may break between a space and a letter or digit when a letter, digit
 * or separator is before the space, and no rule looks across that place. So
 * the text is cut there, but not before a digit: libunibreak 8.0.1 does not
 * see a number at the start of a text as one (1/2 may break there only). A piece of letters, digits and separators has no
 * other break; the provider sees only the rest. The test compares the result
 * with the provider on the whole text. */
amdt_status amdt_unicode_boundaries(const char *text,size_t n,unsigned char *flags,size_t cap)
{
    const unsigned char *s=(const unsigned char *)text;
    char *graph=NULL;
    size_t i,room=0;
    if((!s && n) || (!flags && n)) return AMDT_INVALID_ARGUMENT;
    if(n>AMDT_UNICODE_SPAN_LIMIT || cap<n) return AMDT_LIMIT;
    if(!n) return AMDT_OK;
    if(!valid_utf8(s,n)) return AMDT_INVALID_UTF8;
    for(i=0;i<n;) {
        size_t end=i,k,used;
        int simple=plain(s,n,i)!=0,word=0; /* word: a cut may follow the next space */
        while(end<n) {
            if((used=plain(s,n,end))!=0) {
                if(word==2 && s[end]>'9') break;
                word=1;
            } else if(separator(s[end])) { used=1; word=1; simple=simple && word!=2; }
            else if(s[end]==' ' && word==1) {
                used=1; word=2;
                if(end+1<n && !plain(s,n,end+1)) { simple=0; word=0; }
            } else { used=1; word=0; simple=0; }
            end+=used;
        }
        if(simple) {
            for(k=i;k<end;k+=used) {
                used=plain(s,n,k); if(!used) used=1;
                if(used==2) flags[k]=0;
                flags[k+used-1]=s[k]==' ' && k+1<n?AMDT_U_GRAPHEME|AMDT_U_SOFT:AMDT_U_GRAPHEME;
            }
        } else {
            if(end-i>room) {
                free(graph); room=end-i; graph=malloc(room);
                if(!graph) return AMDT_OUT_OF_MEMORY;
            }
            provider(s+i,end-i,flags+i,graph);
        }
        if(end<n) flags[end-1]=AMDT_U_GRAPHEME|AMDT_U_SOFT;
        i=end;
    }
    flags[n-1]|=AMDT_U_END;
    free(graph); return AMDT_OK;
}
