#include "amdt_action.h"
#include "amdt_textrows.h"
#include "amdt_syntax.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if(!(x)) { fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while(0)
#define RUN(f) do { f(); puts("PASS " #f); ++groups; } while(0)

static amdt_document *parse(const char *s)
{
    amdt_document *d=NULL;
    amdt_options o;
    amdt_options_init(&o); o.gfm=1;
    CHECK(amdt_parse(s,strlen(s),&o,&d)==AMDT_OK);
    return d;
}
static uint32_t find(const amdt_document *d,amdt_kind kind,const char *text,uint32_t from)
{
    uint32_t i;
    for(i=from;i<amdt_node_count(d);++i) {
        const amdt_node *n=amdt_get_node(d,i);
        amdt_view v=amdt_string(d,n->text);
        if(n->kind==kind && (!text||(v.length==strlen(text)&&!memcmp(v.data,text,v.length)))) return i;
    }
    CHECK(0); return AMDT_NONE;
}
static void expect_copy(const amdt_document *d,amdt_caret a,amdt_caret b,const char *expected)
{
    amdt_selection r;
    char out[512],small[512];
    size_t n=0,len=strlen(expected);
    memset(small,0x55,sizeof(small));
    CHECK(amdt_selection_init(d,a,b,&r)==AMDT_OK);
    CHECK(amdt_selection_copy(d,&r,NULL,0,&n)==AMDT_OK && n==len);
    CHECK(amdt_selection_copy(d,&r,small,n,&n)==AMDT_LIMIT && small[0]==0x55);
    CHECK(amdt_selection_copy(d,&r,out,sizeof(out),&n)==AMDT_OK && n==len && !strcmp(out,expected));
}
static void semantic_selection(void)
{
    amdt_document *d=parse("Primeiro **café** e [ação](url)\ncontinua  \nfim.\n\nSegundo.");
    uint32_t a=find(d,AMDT_TEXT,"café",0),b=find(d,AMDT_TEXT,"Segundo.",0),
             f=find(d,AMDT_TEXT,"fim.",0),soft=find(d,AMDT_SOFT_BREAK,NULL,0);
    amdt_selection r; size_t len;
    expect_copy(d,(amdt_caret){b,7},(amdt_caret){a,0},"café e ação continua\nfim.\nSegundo");
    expect_copy(d,(amdt_caret){a,3},(amdt_caret){a,5},"é");
    expect_copy(d,(amdt_caret){f,4},(amdt_caret){b,0},"\n");
    expect_copy(d,(amdt_caret){soft,0},(amdt_caret){soft,1}," ");
    expect_copy(d,(amdt_caret){a,3},(amdt_caret){a,3},"");
    CHECK(amdt_selection_init(d,(amdt_caret){a,4},(amdt_caret){a,5},&r)==AMDT_INVALID_ARGUMENT);
    CHECK(amdt_selection_init(d,(amdt_caret){a,0},(amdt_caret){a,5},&r)==AMDT_OK);
    CHECK(amdt_selection_intersects(&r,a,3,5) && !amdt_selection_intersects(&r,a,5,6));
    r.end.offset=999;
    CHECK(amdt_selection_copy(d,&r,NULL,0,&len)==AMDT_INVALID_ARGUMENT);
    amdt_free(d);
}
static void code_copy(void)
{
    const char *expected="int\tx = 42;\n// comentário\n";
    amdt_document *d=parse("~~~c title\nint\tx = 42;\n// comentário\n~~~\n\n```\n```\n");
    amdt_document *other=parse("other");
    uint32_t code=find(d,AMDT_CODE_BLOCK,NULL,0),t=find(d,AMDT_CODE_TEXT,expected,0),
             empty=find(d,AMDT_CODE_BLOCK,NULL,code+1);
    amdt_selection r; char out[128]; size_t len, n=strlen(expected);
    CHECK(amdt_code_copy(d,code,NULL,0,&len)==AMDT_OK && len==n);
    CHECK(amdt_code_copy(d,code,out,sizeof(out),&len)==AMDT_OK && len==n && !strcmp(out,expected));
    expect_copy(d,(amdt_caret){t,0},(amdt_caret){t,(uint32_t)n},expected);
    expect_copy(d,(amdt_caret){t,3},(amdt_caret){t,5},"\tx");
    CHECK(amdt_code_copy(d,empty,out,sizeof(out),&len)==AMDT_OK && !len && !*out);
    CHECK(amdt_code_copy(d,t,NULL,0,&len)==AMDT_INVALID_ARGUMENT);
    CHECK(amdt_selection_init(d,(amdt_caret){t,0},(amdt_caret){t,3},&r)==AMDT_OK);
    CHECK(amdt_selection_copy(other,&r,out,sizeof(out),&len)==AMDT_INVALID_ARGUMENT);
    amdt_free(other); amdt_free(d);
}
static void table_copy(void)
{
    amdt_document *d=parse("| A | B | C |\n| --- | --- | --- |\n| x | | y |");
    uint32_t a=find(d,AMDT_TEXT,"A",0),b=find(d,AMDT_TEXT,"y",0);
    expect_copy(d,(amdt_caret){a,0},(amdt_caret){b,1},"A\tB\tC\nx\t\ty");
    amdt_free(d);
}
static void token(const char *s,const unsigned char *classes,const char *needle,amdt_token t)
{
    const char *p=strstr(s,needle); size_t i;
    CHECK(p);
    for(i=0;i<strlen(needle);++i) CHECK(classes[(size_t)(p-s)+i]==t);
}
static void lexical_profiles(void)
{
    CHECK(amdt_syntax_language((amdt_view){"CPP",3})==AMDT_LANG_C);
    CHECK(amdt_syntax_language((amdt_view){"typescript",10})==AMDT_LANG_JS);
    CHECK(amdt_syntax_language((amdt_view){"python",6})==AMDT_LANG_PYTHON);
    CHECK(amdt_syntax_language((amdt_view){"unknown",7})==AMDT_LANG_PLAIN);

}
static void lexical_checks(void)
{
    unsigned char out[256];
    const char *c="#include <x>\nint integer=42; /* int\nreturn */\nchar *p=\"// z\"; // ok\n";
    const char *py="def f(x):\n    # return\n    return \"\"\"x\n# z\"\"\" + 4\n";
    const char *js="const value = `hello`; // comment\nreturn 123;";
    const char *java="public class Main { boolean b = true; }";
    const char *json="{\"key\":true,\"other\":null,\"n\":4.2}";
    amdt_syntax_lex(AMDT_LANG_C,c,strlen(c),out);
    token(c,out,"#include",AMDT_TOKEN_DIRECTIVE); token(c,out,"int",AMDT_TOKEN_KEYWORD);
    token(c,out,"integer",AMDT_TOKEN_PLAIN); token(c,out,"42",AMDT_TOKEN_NUMBER);
    token(c,out,"/* int\nreturn */",AMDT_TOKEN_COMMENT); token(c,out,"\"// z\"",AMDT_TOKEN_STRING);
    token(c,out,"// ok",AMDT_TOKEN_COMMENT);
    amdt_syntax_lex(AMDT_LANG_PYTHON,py,strlen(py),out);
    token(py,out,"def",AMDT_TOKEN_KEYWORD); token(py,out,"# return",AMDT_TOKEN_COMMENT);
    token(py,out,"\"\"\"x\n# z\"\"\"",AMDT_TOKEN_STRING); token(py,out,"4",AMDT_TOKEN_NUMBER);
    amdt_syntax_lex(AMDT_LANG_JS,js,strlen(js),out);
    token(js,out,"const",AMDT_TOKEN_KEYWORD); token(js,out,"`hello`",AMDT_TOKEN_STRING);
    amdt_syntax_lex(AMDT_LANG_JAVA,java,strlen(java),out);
    token(java,out,"boolean",AMDT_TOKEN_KEYWORD); token(java,out,"Main",AMDT_TOKEN_PLAIN);
    amdt_syntax_lex(AMDT_LANG_JSON,json,strlen(json),out);
    token(json,out,"true",AMDT_TOKEN_KEYWORD); token(json,out,"4.2",AMDT_TOKEN_NUMBER);
    amdt_syntax_lex(AMDT_LANG_PLAIN,c,strlen(c),out);
    token(c,out,c,AMDT_TOKEN_PLAIN);
}
static void lexer_bounds(void)
{
    const char *s="/* unterminated \"\"\" é \\ #\n12e+";
    unsigned char out[128]; size_t i,j; int lang;
    for(lang=AMDT_LANG_PLAIN;lang<=AMDT_LANG_JSON;++lang)
        for(i=0;i<=strlen(s);++i) {
            memset(out,0x55,sizeof(out));
            amdt_syntax_lex((amdt_language)lang,s,i,out+1);
            CHECK(out[0]==0x55 && out[i+1]==0x55);
            for(j=0;j<i;++j) CHECK(out[j+1]<=AMDT_TOKEN_DIRECTIVE);
        }
}
static void link_policy(void)
{
    static const struct {const char *href; amdt_navigation_kind kind;} cases[]={
        {"https://example.org/a",AMDT_NAV_EXTERNAL},
        {"HTTP://example.org",AMDT_NAV_EXTERNAL},
        {"http://[::1]/",AMDT_NAV_EXTERNAL},
        {"mailto:jaime@example.org",AMDT_NAV_EXTERNAL},
        {"guide.md#topic",AMDT_NAV_RELATIVE},
        {"../docs/guide.md",AMDT_NAV_RELATIVE},
        {"guide%20name.md",AMDT_NAV_RELATIVE},
        {"javascript:alert(1)",AMDT_NAV_BLOCKED},
        {"JaVaScRiPt:alert(1)",AMDT_NAV_BLOCKED},
        {"data:text/html,hello",AMDT_NAV_BLOCKED},
        {"file:///tmp/file",AMDT_NAV_BLOCKED},
        {"SYS:Docs/test.md",AMDT_NAV_BLOCKED},
        {"//example.org/a",AMDT_NAV_BLOCKED},
        {"/etc/passwd",AMDT_NAV_BLOCKED},
        {"https://",AMDT_NAV_BLOCKED},
        {"https://user@example.org",AMDT_NAV_BLOCKED},
        {"https://example.org/%0d%0a",AMDT_NAV_BLOCKED},
        {"https://example.org/%22",AMDT_NAV_BLOCKED},
        {"https://example.org/%5c",AMDT_NAV_BLOCKED},
        {"https://example.org/%xx",AMDT_NAV_BLOCKED},
        {"java%73cript%3Aalert",AMDT_NAV_BLOCKED},
        {"mailto:?subject=x",AMDT_NAV_BLOCKED},
        {"#missing",AMDT_NAV_MISSING_ANCHOR},
        {"#",AMDT_NAV_ANCHOR},
    };
    unsigned i;
    for(i=0;i<sizeof(cases)/sizeof(cases[0]);++i) {
        char md[200]; amdt_document *d; amdt_navigation nav; amdt_action a;
        snprintf(md,sizeof(md),"[click](<%s>)",cases[i].href);
        d=parse(md);
        a=amdt_action_for_node(d,find(d,AMDT_LINK,NULL,0));
        CHECK(a.kind==AMDT_ACTION_LINK);
        CHECK(amdt_action_navigation(d,a,&nav)==AMDT_OK);
        if(nav.kind!=cases[i].kind) fprintf(stderr,"route for %s: %d expected %d\n",cases[i].href,nav.kind,cases[i].kind);
        CHECK(nav.kind==cases[i].kind);
        CHECK(nav.target.length==strlen(cases[i].href));
        CHECK(!memcmp(nav.target.data,cases[i].href,nav.target.length));
        amdt_free(d);
    }
}
/* What another program gets: no character that a shell takes for its own. */
static void addresses(void)
{
    static const struct {const char *href,*address;} cases[]={
        {"https://example.org/a?b=1&c=2#d","https://example.org/a?b=1&c=2#d"},
        {"https://example.org/*$x|{y}^","https://example.org/%2A%24x%7C%7By%7D%5E"},
        {"https://example.org/a%20b%2a","https://example.org/a%20b%2a"},
        {"https://example.org/\xc3\xa9","https://example.org/%C3%A9"},
        {"mailto:a@example.org?subject=x%20y","mailto:a@example.org?subject=x%20y"},
        {"mailto:a@example.org?subject=x*",NULL},
        {"mailto:a@example.org?subject=x%2A&body=%7crun",NULL},
        {"mailto:a@example.org?body=%24HOME",NULL},
        {"guide.md",NULL}, {"javascript:x",NULL}, {"#",NULL},
    };
    char md[4000],out[AMDT_ADDRESS_LIMIT+1];
    unsigned i;
    size_t n;
    amdt_document *d; amdt_navigation nav;
    for(i=0;i<sizeof(cases)/sizeof(cases[0]);++i) {
        snprintf(md,sizeof(md),"[click](<%s>)",cases[i].href);
        d=parse(md);
        CHECK(amdt_action_navigation(d,amdt_action_for_node(d,find(d,AMDT_LINK,NULL,0)),&nav)==AMDT_OK);
        if(!cases[i].address) CHECK(amdt_action_address(&nav,out,sizeof(out),&n)==AMDT_INVALID_ARGUMENT);
        else {
            CHECK(amdt_action_address(&nav,NULL,0,&n)==AMDT_OK && n==strlen(cases[i].address));
            CHECK(amdt_action_address(&nav,out,n,&n)==AMDT_LIMIT);
            CHECK(amdt_action_address(&nav,out,n+1,&n)==AMDT_OK && !strcmp(out,cases[i].address));
        }
        amdt_free(d);
    }
    for(i=0;i<2;++i) { /* as long as allowed, and one more */
        size_t j=(size_t)snprintf(md,sizeof(md),"[click](<https://e.org/");
        while(j<9+AMDT_ADDRESS_LIMIT+i) md[j++]='a';
        strcpy(md+j,">)");
        d=parse(md);
        CHECK(amdt_action_navigation(d,amdt_action_for_node(d,find(d,AMDT_LINK,NULL,0)),&nav)==AMDT_OK);
        CHECK(amdt_action_address(&nav,out,sizeof(out),&n)==(i?AMDT_LIMIT:AMDT_OK));
        amdt_free(d);
    }
}
/* What the user is told about a target. */
static void answers(void)
{
    static const struct {const char *md,*said,*why;} cases[]={
        {"[a](https://e.org/\xc3\xa9)","Link: https://e.org/\xe9",NULL}, {"[a](#x)\n\n# x","Link: #x",NULL},
        {"[a](#y)","Link: #y","no heading has this name"}, {"[a](b.md)","Link: b.md",NULL},
        {"[a](javascript:x)","Link: javascript:x","this kind of address is not allowed"}, {"[a]()","Link: ","it has no address"},
        {"[a](mailto:a@b.c?subject=%2A)","Link: mailto:a@b.c?subject=%2A","the address is not safe to pass on"},
    };
    char out[64];
    unsigned i;
    amdt_document *d; amdt_navigation nav;
    for(i=0;i<sizeof(cases)/sizeof(cases[0]);++i) {
        const char *why;
        uint32_t n;
        d=parse(cases[i].md); n=find(d,AMDT_LINK,NULL,0);
        CHECK(amdt_action_describe(d,n,out,sizeof(out))==strlen(cases[i].said) && !strcmp(out,cases[i].said));
        CHECK(amdt_action_describe(d,n,out,4)==3 && !strcmp(out,"Lin"));
        CHECK(amdt_action_navigation(d,amdt_action_for_node(d,n),&nav)==AMDT_OK); why=amdt_action_refusal(&nav);
        CHECK(why==cases[i].why || (why && cases[i].why && !strcmp(why,cases[i].why)));
        amdt_free(d);
    }
    d=parse("```\nx\n```\n\n? \xe6\xbc\xa2\xe5\xad\x97 \xc3\xa9 \xe2\x82\xac");
    CHECK(amdt_action_describe(d,find(d,AMDT_CODE_BLOCK,NULL,0),out,sizeof(out)) && !strcmp(out,"Copy this code"));
    CHECK(!amdt_action_describe(d,0,out,sizeof(out)) && !*out && !amdt_action_describe(d,AMDT_NONE,out,sizeof(out)));
    CHECK(amdt_text_missing(d)==2);
    amdt_free(d); CHECK(!amdt_action_refusal(NULL));
}
static void relative(const char *target,const char *document,int latin1,const char *want,const char *part)
{
    char md[300],out[200]="";
    amdt_document *d;
    amdt_navigation nav;
    amdt_view fragment={"",0};
    amdt_status s;
    uint32_t i;
    snprintf(md,sizeof(md),"[x](%s)",target); d=parse(md);
    for(i=1;amdt_get_node(d,i) && amdt_get_node(d,i)->kind!=AMDT_LINK;++i) {}
    CHECK(amdt_action_navigation(d,amdt_action_for_node(d,i),&nav)==AMDT_OK);
    s=amdt_action_path(&nav,document,latin1,out,sizeof(out),&fragment);
    if(want?s!=AMDT_OK || strcmp(out,want) || fragment.length!=strlen(part) || memcmp(fragment.data,part,fragment.length):s==AMDT_OK) {
        printf("path %s from %s: %d %s\n",target,document,(int)s,out); CHECK(0);
    }
    if(want) CHECK(amdt_action_path(&nav,document,latin1,out,strlen(want),&fragment)==AMDT_LIMIT);
    amdt_free(d);
}
static void paths(void)
{
    const char *at="Work:docs/a/me.md";
    relative("other.md#second",at,0,"Work:docs/a/other.md","#second");
    relative("other.md?x#y",at,0,"Work:docs/a/other.md","#y");
    relative("../b/./c//d%20e.md",at,0,"Work:docs/b/c/d e.md","");
    relative("../../top.md",at,0,"Work:top.md",""); relative("../../../top.md",at,0,NULL,NULL);
    relative("x.md","Work:me.md",0,"Work:x.md",""); relative("..","Work:docs/me.md",0,"Work:","");
    relative("x.md","Work:docs/a//me.md",0,"Work:docs/x.md",""); relative("x.md","Work:/me.md",0,NULL,NULL);
    relative("x.md","me.md",0,NULL,NULL); relative("x.md",":me.md",0,NULL,NULL);
    relative("x.md","SYS:docs/\xcd\x6e/me.md",1,"SYS:docs/\xcd\x6e/x.md","");
    relative("\xc3\x8dndice.md",at,0,"Work:docs/a/\xc3\x8dndice.md",""); relative("%C3%8Dndice.md",at,1,"Work:docs/a/\xcdndice.md","");
    relative("a/b%2Fc.md",at,0,NULL,NULL); relative("a/b%3Ac.md",at,0,NULL,NULL); relative("?x",at,0,NULL,NULL);
    relative("RAM:x.md",at,0,NULL,NULL); relative("/x.md",at,0,NULL,NULL); relative("#x",at,0,NULL,NULL);
}
/* Everything found on the way round, as text; '|' where it goes round. */
static void search(const char *md,const char *text,int direction,const char *want)
{
    amdt_document *d=parse(md);
    amdt_selection from={d,{0,0},{0,0}},found;
    char out[256]="",part[64];
    size_t n;
    int i,wrapped;
    for(i=0;i<8;++i) {
        CHECK(amdt_search(d,text,strlen(text),&from,direction,&found,&wrapped)==AMDT_OK);
        if(!found.document) { strcat(out,"-"); break; }
        if(wrapped) { strcat(out,"|"); if(i) break; }
        CHECK(amdt_selection_copy(d,&found,part,sizeof(part),&n)==AMDT_OK);
        strcat(out,part); strcat(out,";"); from=found;
    }
    if(strcmp(out,want)) { printf("search %s: %s, not %s\n",text,out,want); CHECK(0); }
    amdt_free(d);
}
static void searches(void)
{
    char longer[200];
    amdt_document *d=parse("x");
    amdt_selection from={d,{0,0},{0,0}},found;
    int wrapped;
    search("One **t**wo *THR*ee\n\nthree `th`[re](x)e","three",1,"THRee;three;three;|");
    search("One **t**wo *THR*ee\n\nthree `th`[re](x)e","three",-1,"|three;three;THRee;|");
    search("a b\nc d\\\ne","b c D  e",1,"b c d\ne;|");
    search("a b\n\nc","b c",1,"-"); search("|a|b|\n|-|-|\n|c|d|","a b",1,"-");
    search("aaaa","aa",1,"aa;aa;|"); search("aaaa","aa",-1,"|aa;aa;|");
    search("x","  ",1,"-"); search("x","",1,"-"); search("","x",1,"-");
    search("\xc3\x81gua \xce\xa3\xce\xaf\xcf\x82 \xd0\x96\xd0\x81 \xc5\xbd \xe2\x80\x9cq\xe2\x80\x9d \xe2\x80\x94","\xc3\xa1GUA \xcf\x83\xce\xaf\xcf\x83 \xd0\xb6\xd1\x91 \xc5\xbe \"q\" -",1,
           "\xc3\x81gua \xce\xa3\xce\xaf\xcf\x82 \xd0\x96\xd0\x81 \xc5\xbd \xe2\x80\x9cq\xe2\x80\x9d \xe2\x80\x94;|");
    search("```\nint  x;\nint y;\n```","x; int",1,"x;\nint;|"); search("a [b](needle) c","needle",1,"-");
    memset(longer,'a',sizeof(longer));
    CHECK(amdt_search(d,longer,AMDT_SEARCH_LIMIT,&from,1,&found,&wrapped)==AMDT_OK && !found.document);
    CHECK(amdt_search(d,longer,AMDT_SEARCH_LIMIT+1,&from,1,&found,&wrapped)==AMDT_LIMIT);
    CHECK(amdt_search(d,"x",1,&from,0,&found,&wrapped)==AMDT_INVALID_ARGUMENT);
    amdt_free(d);
}
static void anchors_and_clicks(void)
{
    amdt_document *d=parse("[go](#a%C3%A7%C3%A3o-e-caf%C3%A9) [top](#) [bad](#other)\n\n## Ação e **Café!**\n\n## Ação e Café!\n\n~~~c\nx\n~~~");
    amdt_document *other=parse("[go](#other)");
    uint32_t l=find(d,AMDT_LINK,NULL,0),h=find(d,AMDT_HEADING,NULL,0),
             code=find(d,AMDT_CODE_BLOCK,NULL,0);
    amdt_action a=amdt_action_for_node(d,l),b=amdt_action_for_node(d,find(d,AMDT_LINK,NULL,l+1)),
                c=amdt_action_for_node(d,code);
    amdt_navigation nav;
    char out[16];size_t len;
    CHECK(amdt_action_click(a,a,0).kind==AMDT_ACTION_LINK);
    CHECK(amdt_action_click(a,a,1).kind==AMDT_ACTION_NONE);
    CHECK(amdt_action_click(a,b,0).kind==AMDT_ACTION_NONE);
    CHECK(amdt_action_click(a,amdt_action_for_node(other,find(other,AMDT_LINK,NULL,0)),0).kind==AMDT_ACTION_NONE);
    CHECK(amdt_action_navigation(d,a,&nav)==AMDT_OK && nav.kind==AMDT_NAV_ANCHOR && nav.anchor==h);
    CHECK(amdt_action_navigation(d,b,&nav)==AMDT_OK && nav.kind==AMDT_NAV_ANCHOR && nav.anchor==0);
    CHECK(amdt_action_navigation(other,a,&nav)==AMDT_INVALID_ARGUMENT);
    CHECK(amdt_action_navigation(d,c,&nav)==AMDT_INVALID_ARGUMENT);
    CHECK(amdt_action_copy_code(d,c,out,sizeof(out),&len)==AMDT_OK && len==2 && !strcmp(out,"x\n"));
    CHECK(amdt_action_copy_code(other,c,out,sizeof(out),&len)==AMDT_INVALID_ARGUMENT);
    CHECK(amdt_action_copy_code(d,a,out,sizeof(out),&len)==AMDT_INVALID_ARGUMENT);
    amdt_free(other); amdt_free(d);
}
/* Tabs and spaces before code are the author's, except where a list or quote
 * takes part of a tab. */
static void code_indent(void)
{
    static const struct { const char *md,*text; } cases[]={
        {"```make\nall:\n\tcc -o x\n\t\tdeep\n  \tmixed\n\t  after\n```\n","all:\n\tcc -o x\n\t\tdeep\n  \tmixed\n\t  after\n"},
        {"~~~\n\t\t\t\t\t\tsix\n                        24\n~~~","\t\t\t\t\t\tsix\n                        24\n"},
        {"- a\n\n  ```\n  \tb\n      c\n  ```\n","\tb\n    c\n"},
        {"> ```\n> \tb\n>\tc\n>\t\td\n> ```\n","\tb\n  c\n  \td\n"},
        {"    \tindented\n\t\ttwo\n","\tindented\n\ttwo\n"},
        {"\xef\xbb\xbf```\r\n\ta\r\n\r\n\tb\r\n```\r\n","\ta\n\n\tb\n"},
        {"```\n\t\n a\n \t \n```\n","\t\n a\n \t \n"},
        {"\t\n\ta\n\t\t\n\tb\n\t\t\n","a\n\t\nb\n"},
    };
    unsigned i;
    for(i=0;i<sizeof(cases)/sizeof(cases[0]);++i) {
        amdt_document *d=parse(cases[i].md); char out[256]; size_t n;
        CHECK(amdt_code_copy(d,find(d,AMDT_CODE_BLOCK,NULL,0),out,sizeof(out),&n)==AMDT_OK);
        if(strcmp(out,cases[i].text)) fprintf(stderr,"case %u: [%s]\n",i,out);
        CHECK(n==strlen(cases[i].text) && !strcmp(out,cases[i].text));
        amdt_free(d);
    }
}
static void whole_document(void)
{
    static const struct { const char *md,*text; } cases[]={
        {"# \xd7\xa9\xd7\x9c\xd7\x95\xd7\x9d **\xce\xb1**\n\na\nb  \nc\n\n- \xe6\xbc\xa2 e\xcc\x81\n\n| x | y |\n|---|---|\n| 1 | |\n\n```c\n\ta  = 1;\n\n\tb;\n```\n\n![alt](p.png)\n",
         "\xd7\xa9\xd7\x9c\xd7\x95\xd7\x9d \xce\xb1\na b\nc\n\xe6\xbc\xa2 e\xcc\x81\nx\ty\n1\t\n\ta  = 1;\n\n\tb;\n\nalt"},
        {"---\n\n***\n",NULL},
        {"",NULL},
    };
    unsigned i;
    for(i=0;i<sizeof(cases)/sizeof(cases[0]);++i) {
        amdt_document *d=parse(cases[i].md); amdt_selection all; char out[256]; size_t n;
        CHECK(amdt_selection_all(d,&all)==AMDT_OK && (all.document!=NULL)==(cases[i].text!=NULL));
        if(cases[i].text) {
            CHECK(amdt_selection_valid(d,&all) && amdt_selection_copy(d,&all,out,sizeof(out),&n)==AMDT_OK);
            if(strcmp(out,cases[i].text)) fprintf(stderr,"[%s]\n",out);
            CHECK(n==strlen(cases[i].text) && !strcmp(out,cases[i].text));
        }
        amdt_free(d);
    }
    CHECK(amdt_selection_all(NULL,NULL)==AMDT_INVALID_ARGUMENT);
}
int main(void)
{
    unsigned groups=0;
    RUN(semantic_selection); RUN(code_copy); RUN(table_copy); RUN(code_indent); RUN(whole_document); RUN(lexical_profiles);
    RUN(lexical_checks); RUN(lexer_bounds); RUN(link_policy); RUN(addresses); RUN(answers); RUN(searches); RUN(paths); RUN(anchors_and_clicks);
    printf("%u selection/copy/syntax/action groups passed\n",groups); return 0;
}
