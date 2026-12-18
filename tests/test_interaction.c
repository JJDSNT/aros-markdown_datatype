#include "amdt_selection.h"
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
int main(void)
{
    unsigned groups=0;
    RUN(semantic_selection); RUN(code_copy); RUN(table_copy); RUN(lexical_profiles);
    RUN(lexical_checks); RUN(lexer_bounds);
    printf("%u selection/copy/syntax groups passed\n",groups); return 0;
}
