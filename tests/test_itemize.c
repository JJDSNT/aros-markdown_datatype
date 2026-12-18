#include "amdt_itemize.h"
#include "amdt_unicode.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if(!(x)) { fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while(0)
#define RUN(f) do { f(); puts("PASS " #f); ++groups; } while(0)

static void expect(const char *s,const char *const *parts,uint32_t n,int cjk)
{
    amdt_script_items r={0};
    uint32_t i,offset=0;
    CHECK(amdt_itemize_ltr(s,strlen(s),&r)==AMDT_OK && r.count==n && r.cjk==cjk);
    for(i=0;i<n;++i) {
        CHECK(r.items[i].offset==offset && r.items[i].length==strlen(parts[i]));
        CHECK(!memcmp(s+offset,parts[i],r.items[i].length));
        offset+=r.items[i].length;
        CHECK(r.boundaries[offset-1]&AMDT_U_GRAPHEME);
    }
    CHECK(offset==strlen(s));
    amdt_script_items_free(&r);
    CHECK(!r.items && !r.boundaries && !r.count);
}
static void script_runs(void)
{
    const char *parts[]={"é","漢字","かな","カナ","क्षि","Б","Ω","ação"};
    expect("é漢字かなカナक्षिБΩação",parts,8,1);
    expect("AROSБΩ",&(const char *const[]){"AROS","Б","Ω"}[0],3,0);
}
static void neutral_resolution(void)
{
    const char *parts[]={"(AROS-","漢字・","カナ。","OK)"};
    expect("(AROS-漢字・カナ。OK)",parts,4,1);
    expect("「漢字」",&(const char *const[]){"「漢字」"}[0],1,1);
    expect("123!",&(const char *const[]){"123!"}[0],1,0);
    expect("カナー漢",&(const char *const[]){"カナー","漢"}[0],2,1);
}
static void grapheme_integrity(void)
{
    const char *parts[]={"á","漢\xef\xb8\x80","क्षि","é"};
    expect("á漢\xef\xb8\x80" "क्षिé",parts,4,1);
}
static void rejected(void)
{
    const char *bad[]={"aسلام","漢אב","a\xe2\x80\x8f漢","a\xe2\x81\xa7漢",
       "a؛漢","a\xcc\x81\xe0\xa4\xbf漢","a😀漢","a\xe2\x80\x8d漢",
       "a\xf4\x8f\xbf\xbf漢","\xcc\x81漢","a\n漢"};
    size_t i;
    amdt_script_items r={0};
    for(i=0;i<sizeof(bad)/sizeof(bad[0]);++i)
        CHECK(amdt_itemize_ltr(bad[i],strlen(bad[i]),&r)==AMDT_RENDER_ERROR && !r.items && !r.boundaries);
    CHECK(amdt_itemize_ltr("\xc0\x80",2,&r)==AMDT_INVALID_UTF8 && !r.items);
    CHECK(amdt_itemize_ltr("a\0漢",5,&r)==AMDT_RENDER_ERROR && !r.items);
    CHECK(amdt_itemize_ltr("",0,&r)==AMDT_INVALID_ARGUMENT && !r.items);
    CHECK(amdt_itemize_ltr("a",AMDT_UNICODE_SPAN_LIMIT+1,&r)==AMDT_LIMIT && !r.items);
    CHECK(amdt_itemize_ltr("a",1,NULL)==AMDT_INVALID_ARGUMENT);
}
static void bounded_items(void)
{
    char *many=malloc(AMDT_ITEM_LIMIT*3u);
    amdt_script_items r={0};
    uint32_t i;
    CHECK(many);
    for(i=0;i<AMDT_ITEM_LIMIT/2+1;++i) memcpy(many+3u*i,"aΩ",3);
    CHECK(amdt_itemize_ltr(many,3u*(AMDT_ITEM_LIMIT/2),&r)==AMDT_OK && r.count==AMDT_ITEM_LIMIT);
    amdt_script_items_free(&r);
    CHECK(amdt_itemize_ltr(many,3u*(AMDT_ITEM_LIMIT/2)+1,&r)==AMDT_LIMIT && !r.items && !r.boundaries);
    free(many);
}
int main(void)
{
    unsigned groups=0;
    RUN(script_runs); RUN(neutral_resolution); RUN(grapheme_integrity); RUN(rejected); RUN(bounded_items);
    printf("%u itemization groups passed\n",groups); return 0;
}
