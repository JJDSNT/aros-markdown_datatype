#ifndef AMDT_SYNTAX_H
#define AMDT_SYNTAX_H
#include "amdt.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef enum {
    AMDT_TOKEN_PLAIN, AMDT_TOKEN_KEYWORD, AMDT_TOKEN_STRING,
    AMDT_TOKEN_NUMBER, AMDT_TOKEN_COMMENT, AMDT_TOKEN_DIRECTIVE
} amdt_token;
typedef enum {
    AMDT_LANG_PLAIN, AMDT_LANG_C, AMDT_LANG_JAVA, AMDT_LANG_JS,
    AMDT_LANG_PYTHON, AMDT_LANG_JSON
} amdt_language;
amdt_language amdt_syntax_language(amdt_view identifier);
/* One byte per semantic UTF-8 byte, no allocations, no execution or parsing
 * of external grammars. Approximate lexical coloring; unknown language plain.
 * The caller supplies length bytes of output, disjoint from the input. */
void amdt_syntax_lex(amdt_language lang,const char *text,size_t length,unsigned char *out);
#ifdef __cplusplus
}
#endif
#endif
