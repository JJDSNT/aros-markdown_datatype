#include "amdt_syntax.h"
#include <string.h>

static int same(amdt_view v,const char *s)
{
    size_t i,n=strlen(s);
    if (!v.data || n!=v.length) return 0;
    for(i=0;i<n;++i) {
        unsigned char c=(unsigned char)v.data[i];
        if (c>='A' && c<='Z') c=(unsigned char)(c+('a'-'A'));
        if (c!=(unsigned char)s[i]) return 0;
    }
    return 1;
}
amdt_language amdt_syntax_language(amdt_view v)
{
    if (same(v,"c")||same(v,"h")||same(v,"cpp")||same(v,"c++")||same(v,"cxx")||same(v,"hpp"))
        return AMDT_LANG_C;
    if (same(v,"java")) return AMDT_LANG_JAVA;
    if (same(v,"js")||same(v,"javascript")||same(v,"ts")||same(v,"typescript")) return AMDT_LANG_JS;
    if (same(v,"py")||same(v,"python")||same(v,"python3")) return AMDT_LANG_PYTHON;
    if (same(v,"json")) return AMDT_LANG_JSON;
    return AMDT_LANG_PLAIN;
}
static int alpha(unsigned char c)
{ return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_'||c>=0x80; }
static int digit(unsigned char c) { return c>='0'&&c<='9'; }
static int ident(unsigned char c) { return alpha(c)||digit(c); }
static const char *words(amdt_language lang)
{
    switch(lang) {
    case AMDT_LANG_C:
        return "alignas alignof auto bool break case catch char class const constexpr continue default delete do double else enum explicit extern false float for friend goto if inline int long namespace new nullptr operator private protected public register return short signed sizeof static struct switch template this throw true try typedef typename union unsigned using virtual void volatile while _Bool _Atomic _Static_assert NULL";
    case AMDT_LANG_JAVA:
        return "abstract assert boolean break byte case catch char class const continue default do double else enum extends final finally float for if implements import instanceof int interface long native new null package private protected public return short static super switch synchronized this throw throws transient true false try void volatile while var record yield";
    case AMDT_LANG_JS:
        return "as async await break case catch class const continue debugger default delete do else export extends false finally for from function if import in instanceof interface let new null of private protected public return static super switch this throw true try type typeof undefined var void while with yield";
    case AMDT_LANG_PYTHON:
        return "and as assert async await break class continue def del elif else except False finally for from global if import in is lambda None nonlocal not or pass raise return True try while with yield match case";
    case AMDT_LANG_JSON: return "true false null";
    default: return "";
    }
}
static int keyword(amdt_language lang,const char *s,size_t n)
{
    const char *p=words(lang);
    while(*p) {
        const char *end=p;
        while(*end && *end!=' ') ++end;
        if ((size_t)(end-p)==n && !memcmp(p,s,n)) return 1;
        p=*end?end+1:end;
    }
    return 0;
}
void amdt_syntax_lex(amdt_language lang,const char *s,size_t n,unsigned char *out)
{
    size_t i=0,j;
    int line_prefix=1;
    if (!s || !out || !n) return;
    memset(out,AMDT_TOKEN_PLAIN,n);
    if (lang<=AMDT_LANG_PLAIN || lang>AMDT_LANG_JSON) return;
    while(i<n) {
        unsigned char c=(unsigned char)s[i];
        amdt_token token=AMDT_TOKEN_PLAIN;
        j=i+1;
        if ((lang==AMDT_LANG_PYTHON && c=='#') ||
            (lang==AMDT_LANG_C && c=='#' && line_prefix) ||
            ((lang==AMDT_LANG_C||lang==AMDT_LANG_JAVA||lang==AMDT_LANG_JS) &&
                c=='/' && n-i>1 && s[i+1]=='/')) {
            token=(lang==AMDT_LANG_C && c=='#')?AMDT_TOKEN_DIRECTIVE:AMDT_TOKEN_COMMENT;
            while(j<n && s[j]!='\n' && s[j]!='\r') ++j;
        } else if ((lang==AMDT_LANG_C||lang==AMDT_LANG_JAVA||lang==AMDT_LANG_JS) &&
                c=='/' && n-i>1 && s[i+1]=='*') {
            token=AMDT_TOKEN_COMMENT; j=i+2;
            while(j<n) {
                if (n-j>1 && s[j]=='*' && s[j+1]=='/') { j+=2; break; }
                ++j;
            }
        } else if (c=='"' || (c=='\''&&lang!=AMDT_LANG_JSON) ||
                    (c=='`'&&lang==AMDT_LANG_JS)) {
            int triple=lang==AMDT_LANG_PYTHON && n-i>=3 && s[i+1]==(char)c && s[i+2]==(char)c;
            token=AMDT_TOKEN_STRING;
            if (triple) j=i+3;
            while(j<n) {
                if (s[j]=='\\' && n-j>1) { j+=2; continue; }
                if (s[j]==(char)c) {
                    if (!triple) { ++j; break; }
                    if (n-j>=3 && s[j+1]==(char)c && s[j+2]==(char)c) { j+=3; break; }
                }
                if (!triple && c!='`' && (s[j]=='\n'||s[j]=='\r')) break;
                ++j;
            }
        } else if (digit(c)) {
            token=AMDT_TOKEN_NUMBER;
            while(j<n && (ident((unsigned char)s[j])||s[j]=='.'||
                    ((s[j]=='+'||s[j]=='-')&&(s[j-1]=='e'||s[j-1]=='E'||s[j-1]=='p'||s[j-1]=='P')))) ++j;
        } else if (alpha(c) || (lang==AMDT_LANG_JS && c=='$')) {
            while(j<n && (ident((unsigned char)s[j]) || (lang==AMDT_LANG_JS && s[j]=='$'))) ++j;
            if (keyword(lang,s+i,j-i)) token=AMDT_TOKEN_KEYWORD;
        }
        if(token!=AMDT_TOKEN_PLAIN) memset(out+i,(unsigned char)token,j-i);
        /* Directive prefix is true only for spaces/tabs since a newline. */
        for(;i<j;++i) {
            if(s[i]=='\n'||s[i]=='\r') line_prefix=1;
            else if(s[i]!=' '&&s[i]!='\t') line_prefix=0;
        }
    }
}
