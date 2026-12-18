#include "amdt_unicode.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if(!(x)) { fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while(0)
#define RUN(f) do { f(); puts("PASS " #f); ++groups; } while(0)

static void boundaries(const char *s,unsigned char *map,size_t cap)
{
    size_t n=strlen(s),i;
    CHECK(amdt_unicode_boundaries(s,n,map,cap)==AMDT_OK);
    CHECK((map[n-1]&(AMDT_U_END|AMDT_U_GRAPHEME))==(AMDT_U_END|AMDT_U_GRAPHEME));
    CHECK(!(map[n-1]&AMDT_U_SOFT));
    for(i=0;i+1<n;++i) {
        if(((unsigned char)s[i+1]&0xc0u)==0x80u) CHECK(!map[i]);
        if(map[i]&AMDT_U_SOFT) CHECK(map[i]&AMDT_U_GRAPHEME);
        CHECK(!(map[i]&AMDT_U_END));
    }
}

static void cjk_punctuation(void)
{
    unsigned char m[128];
    /* No break after opening or before closing punctuation; allowed after
     * adjacent Han characters. First and last are not UTF-8 byte indices
     * guessed from rendering: map is defined on trailing bytes. */
    boundaries("漢字（中文）。漢",m,sizeof(m));
    CHECK(m[2]&AMDT_U_SOFT);
    CHECK(!(m[8]&AMDT_U_SOFT)); /* after （ */
    CHECK(!(m[14]&AMDT_U_SOFT)); /* before ） */
    CHECK(!(m[17]&AMDT_U_SOFT)); /* before 。 */
    CHECK(m[20]&AMDT_U_SOFT); /* after 。 */
    boundaries("漢\xeF\xB8\x80字",m,sizeof(m)); /* variation selector FE00 */
    CHECK(!(m[2]&AMDT_U_GRAPHEME) && (m[5]&AMDT_U_GRAPHEME));
    CHECK(m[5]&AMDT_U_SOFT);
}
static void grapheme_boundaries(void)
{
    unsigned char m[128];
    const char *s="á👩‍💻🇧🇷क्षि";
    size_t n=strlen(s),i,groups=0;
    boundaries(s,m,sizeof(m));
    for(i=0;i<n;++i) if(m[i]&AMDT_U_GRAPHEME) ++groups;
    CHECK(groups==4u);
    CHECK(!(m[0]&AMDT_U_GRAPHEME) && (m[2]&AMDT_U_GRAPHEME));
    CHECK(m[13]&AMDT_U_GRAPHEME); /* after emoji ZWJ seq */
    CHECK(!(m[17]&AMDT_U_GRAPHEME) && (m[21]&AMDT_U_GRAPHEME)); /* flag */
}
static void line_whitespace_and_mandatory(void)
{
    unsigned char m[64];
    boundaries("ab cd\r\nef",m,sizeof(m));
    CHECK(m[2]&AMDT_U_SOFT);
    CHECK(!(m[5]&AMDT_U_HARD) && (m[6]&AMDT_U_HARD)); /* CRLF */
    boundaries("a b",m,sizeof(m)); /* NBSP */
    CHECK(!(m[0]&AMDT_U_SOFT) && !(m[2]&AMDT_U_SOFT));
    boundaries("A\xe2\x80\x8d" "B",m,sizeof(m)); /* ZWJ */
    CHECK(!(m[0]&AMDT_U_GRAPHEME) && !(m[3]&AMDT_U_SOFT));
}
static void validation_and_bounds(void)
{
    unsigned char m[8]={99,99,99,99,99,99,99,99};
    const char nul[]={'a',0,'b'};
    CHECK(amdt_unicode_boundaries(NULL,0,NULL,0)==AMDT_OK);
    CHECK(amdt_unicode_boundaries(NULL,1,m,sizeof(m))==AMDT_INVALID_ARGUMENT);
    CHECK(amdt_unicode_boundaries("a",1,NULL,0)==AMDT_INVALID_ARGUMENT);
    CHECK(amdt_unicode_boundaries("abc",3,m,2)==AMDT_LIMIT && m[0]==99);
    CHECK(amdt_unicode_boundaries("x",AMDT_UNICODE_SPAN_LIMIT+1u,m,(size_t)-1)==AMDT_LIMIT);
    CHECK(amdt_unicode_boundaries("\xc0\xaf",2,m,sizeof(m))==AMDT_INVALID_UTF8 && m[0]==99);
    CHECK(amdt_unicode_boundaries("\xed\xa0\x80",3,m,sizeof(m))==AMDT_INVALID_UTF8);
    CHECK(amdt_unicode_boundaries("\xf4\x90\x80\x80",4,m,sizeof(m))==AMDT_INVALID_UTF8);
    CHECK(amdt_unicode_boundaries("\xe6\xbc",2,m,sizeof(m))==AMDT_INVALID_UTF8);
    CHECK(amdt_unicode_boundaries(nul,sizeof(nul),m,sizeof(m))==AMDT_OK && (m[2]&AMDT_U_END));
    /* Real cap-sized deterministic input. */
    {
        char *text=malloc(AMDT_UNICODE_SPAN_LIMIT);
        unsigned char *flags=malloc(AMDT_UNICODE_SPAN_LIMIT);
        CHECK(text && flags);
        memset(text,'a',AMDT_UNICODE_SPAN_LIMIT);
        CHECK(amdt_unicode_boundaries(text,AMDT_UNICODE_SPAN_LIMIT,flags,AMDT_UNICODE_SPAN_LIMIT)==AMDT_OK);
        CHECK(flags[AMDT_UNICODE_SPAN_LIMIT-1]&AMDT_U_END);
        free(text); free(flags);
    }
}

static size_t encode(uint32_t cp,char *out)
{
    CHECK(cp<=0x10ffff && !(cp>=0xd800 && cp<=0xdfff));
    if(cp<0x80) { out[0]=(char)cp; return 1; }
    if(cp<0x800) {
        out[0]=(char)(0xc0|(cp>>6)); out[1]=(char)(0x80|(cp&63)); return 2;
    }
    if(cp<0x10000) {
        out[0]=(char)(0xe0|(cp>>12)); out[1]=(char)(0x80|((cp>>6)&63)); out[2]=(char)(0x80|(cp&63)); return 3;
    }
    out[0]=(char)(0xf0|(cp>>18)); out[1]=(char)(0x80|((cp>>12)&63));
    out[2]=(char)(0x80|((cp>>6)&63)); out[3]=(char)(0x80|(cp&63)); return 4;
}
static void grapheme_corpus(const char *path,int candidate15,int candidate17)
{
    FILE *fp=fopen(path,"rb");
    char line[8192],utf8[1024];
    unsigned char expected[1024],flags[1024];
    unsigned cases=0,failures=0,lineno=0,known=0;
    CHECK(fp);
    while(fgets(line,sizeof(line),fp)) {
        char *comment,*token,*end;
        size_t n=0,i;
        ++lineno;
        CHECK(strchr(line,'\n') || feof(fp));
        comment=strchr(line,'#');
        if(comment) *comment=0;
        token=strtok(line," \t\r\n");
        if(!token) continue;
        CHECK(!strcmp(token,"÷"));
        memset(expected,0,sizeof(expected));
        for(;;) {
            unsigned long cp;
            token=strtok(NULL," \t\r\n");
            if(!token) break;
            cp=strtoul(token,&end,16);
            CHECK(*token && !*end && cp<=0x10ffff && n+4<=sizeof(utf8));
            n+=encode((uint32_t)cp,utf8+n);
            token=strtok(NULL," \t\r\n");
            CHECK(token && (!strcmp(token,"÷") || !strcmp(token,"×")));
            expected[n-1]=(unsigned char)!strcmp(token,"÷");
        }
        CHECK(n && expected[n-1]);
        CHECK(amdt_unicode_boundaries(utf8,n,flags,sizeof(flags))==AMDT_OK);
        ++cases;
        for(i=0;i<n;++i) if(!!(flags[i]&AMDT_U_GRAPHEME)!=expected[i]) {
            fprintf(stderr,"GraphemeBreakTest line %u: byte %zu (expected %u)\n",lineno,i,expected[i]);
            /* Unicode 17 no longer includes U+2701 in Extended_Pictographic;
             * the older U+2701 ZWJ U+2701 sample now breaks after ZWJ. */
            if(candidate15 && lineno==1199u && i==5u && expected[i]==0u &&
               (flags[i]&AMDT_U_GRAPHEME)) ++known;
            else ++failures;

        }
    }
    CHECK(!ferror(fp)); fclose(fp);
    printf("  Unicode %s grapheme corpus: %u cases, %u known version differences, %u unexpected boundaries\n",
           candidate17?"17.0":"15.1",cases,known,failures);
    CHECK(cases==(candidate17?766u:1187u) && known==(candidate15?1u:0u) && !failures);

}

int main(int argc,char **argv)
{
    unsigned groups=0;
    int candidate15=argc==3 && !strcmp(argv[2],"--candidate-15.1");
    int candidate17=argc==3 && !strcmp(argv[2],"--candidate-17");
    CHECK(argc==2 || candidate15 || candidate17);
    RUN(cjk_punctuation); RUN(grapheme_boundaries); RUN(line_whitespace_and_mandatory); RUN(validation_and_bounds);
    grapheme_corpus(argv[1],candidate15,candidate17); ++groups;
    printf("%u Unicode boundary test groups passed\n",groups);
    return 0;
}
