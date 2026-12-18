#include "amdt_display_unicode.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if(!(x)) { fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while(0)
#define RUN(f) do { f(); puts("PASS " #f); ++groups; } while(0)

typedef struct { amdt_document *doc; amdt_display *display; amdt_display_unicode *analysis; } fixture;
static fixture build(const char *s)
{
    fixture f={0}; amdt_options o;
    amdt_options_init(&o); o.gfm=1;
    CHECK(amdt_parse(s,strlen(s),&o,&f.doc)==AMDT_OK);
    CHECK(amdt_display_build(f.doc,1,NULL,&f.display)==AMDT_OK);
    CHECK(amdt_display_unicode_build(f.display,&f.analysis)==AMDT_OK);
    return f;
}
static void release(fixture *f)
{
    amdt_display_unicode_free(f->analysis); amdt_display_free(f->display); amdt_free(f->doc);
}
static int eq(amdt_caret a,amdt_caret b) { return a.node==b.node && a.offset==b.offset; }
static void cluster(const char *markdown,const char *text,uint32_t junction)
{
    fixture f=build(markdown);
    amdt_view v=amdt_display_text(f.display);
    size_t n,length;
    const unsigned char *flags=amdt_display_unicode_flags(f.analysis,&n);
    uint32_t off=0,i;
    amdt_caret a,b;
    amdt_selection range;
    char copy[128];
    CHECK(n==strlen(text) && v.length==n && !memcmp(v.data,text,n));
    CHECK(amdt_display_run_count(f.display)>=2);
    CHECK(amdt_display_get_run(f.display,0)->length==junction);
    for(i=0;i+1<n;++i)
        CHECK(!(flags[i]&(AMDT_U_GRAPHEME|AMDT_U_SOFT)));
    CHECK(flags[n-1]&AMDT_U_GRAPHEME);
    CHECK(amdt_display_unicode_snap(f.analysis,junction,AMDT_DISPLAY_BEFORE,&off,&a)==AMDT_OK && off==0);
    CHECK(amdt_display_unicode_snap(f.analysis,junction,AMDT_DISPLAY_AFTER,&off,&b)==AMDT_OK && off==n);
    CHECK(!eq(a,b));
    CHECK(amdt_display_unicode_selection(f.analysis,junction,(uint32_t)n,&range)==AMDT_OK &&
          eq(range.start,a) && eq(range.end,b));
    CHECK(amdt_selection_copy(f.doc,&range,copy,sizeof(copy),&length)==AMDT_OK &&
          length==n && !memcmp(copy,text,n));
    CHECK(amdt_display_unicode_selection(f.analysis,junction,junction,&range)==AMDT_OK &&
          eq(range.start,range.end) && eq(range.end,b));
    release(&f);
}

static void cross_style_clusters(void)
{
    cluster("[a](#)́","á",1);
    cluster("[👩](#)‍💻","👩‍💻",4);
    cluster("[🇧](#)🇷","🇧🇷",4);
    cluster("[क्](#)षि","क्षि",6);
    cluster("[漢](#)\xef\xb8\x80","漢\xef\xb8\x80",3);
    puts("  accent, emoji ZWJ, flag, Indic conjunct and Han VS span separate semantic leaves");
}
static void paragraph_opportunities(void)
{
    fixture f=build("[漢（](#)中文[）字](#)");
    size_t n; const unsigned char *flags=amdt_display_unicode_flags(f.analysis,&n);
    amdt_view v=amdt_display_text(f.display);
    CHECK(n==strlen("漢（中文）字") && !memcmp(v.data,"漢（中文）字",n));
    CHECK((flags[5]&AMDT_U_GRAPHEME) && !(flags[5]&AMDT_U_SOFT)); /* after opening */
    CHECK((flags[11]&AMDT_U_GRAPHEME) && !(flags[11]&AMDT_U_SOFT)); /* before closing */
    CHECK(flags[8]&AMDT_U_SOFT); /* inside CJK */
    release(&f);
    f=build("[漢](#)字"); flags=amdt_display_unicode_flags(f.analysis,&n);
    CHECK(n==6 && (flags[2]&(AMDT_U_SOFT|AMDT_U_GRAPHEME))==(AMDT_U_SOFT|AMDT_U_GRAPHEME));
    release(&f);
    f=build("[a](#)b"); flags=amdt_display_unicode_flags(f.analysis,&n);
    CHECK(n==2 && (flags[0]&AMDT_U_GRAPHEME) && !(flags[0]&AMDT_U_SOFT));
    release(&f);
}
static void breaks_and_neutrals(void)
{
    fixture f=build("A[  ](#)\n[ B](#)  \nC");
    size_t n; const unsigned char *flags=amdt_display_unicode_flags(f.analysis,&n);
    amdt_view v=amdt_display_text(f.display);
    CHECK(n==5 && !memcmp(v.data,"A B\nC",5));
    CHECK(flags[1]&AMDT_U_SOFT);
    CHECK(flags[3]&AMDT_U_HARD);
    release(&f);
}
static void rtl_logical_bytes(void)
{
    fixture f=build("AROS [שלום](#) 123");
    amdt_view v=amdt_display_text(f.display);
    amdt_selection range;
    char buf[64]; size_t n;
    CHECK(v.length==strlen("AROS שלום 123") && !memcmp(v.data,"AROS שלום 123",v.length));
    CHECK(amdt_display_unicode_selection(f.analysis,5,5+(uint32_t)strlen("שלום"),&range)==AMDT_OK);
    CHECK(amdt_selection_copy(f.doc,&range,buf,sizeof(buf),&n)==AMDT_OK && !strcmp(buf,"שלום"));
    /* Analysis retains logical bytes; there is no visual ordering in this API. */
    release(&f);
}
static void invalid_and_empty(void)
{
    fixture f=build("[á](#)");
    amdt_display_unicode *bad=(amdt_display_unicode *)1;
    amdt_caret caret={77,77}; uint32_t off=99; size_t n=99;
    amdt_selection range;
    CHECK(amdt_display_unicode_build(NULL,&bad)==AMDT_INVALID_ARGUMENT && !bad);
    CHECK(amdt_display_unicode_snap(f.analysis,1,AMDT_DISPLAY_BEFORE,&off,&caret)==AMDT_INVALID_ARGUMENT &&
          off==99 && caret.node==77);
    CHECK(amdt_display_unicode_snap(f.analysis,3,AMDT_DISPLAY_AFTER,&off,&caret)==AMDT_INVALID_ARGUMENT);
    CHECK(amdt_display_unicode_selection(f.analysis,2,0,&range)==AMDT_INVALID_ARGUMENT);
    CHECK(amdt_display_unicode_selection(f.analysis,0,1,&range)==AMDT_INVALID_ARGUMENT);
    release(&f);
    f=build("[ ](#)");
    CHECK(!amdt_display_unicode_flags(f.analysis,&n) && !n);
    CHECK(amdt_display_unicode_snap(f.analysis,0,AMDT_DISPLAY_AFTER,&off,&caret)==AMDT_INVALID_ARGUMENT);
    release(&f);
}

int main(void)
{
    unsigned groups=0;
    RUN(cross_style_clusters); RUN(paragraph_opportunities); RUN(breaks_and_neutrals);
    RUN(rtl_logical_bytes); RUN(invalid_and_empty);
    printf("%u whole-display Unicode analysis groups passed\n",groups); return 0;
}
