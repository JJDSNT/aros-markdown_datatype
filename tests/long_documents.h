/* Ordinary and hostile documents of any length, most of them one single block. */
#ifndef LONG_DOCUMENTS_H
#define LONG_DOCUMENTS_H
#include <stdlib.h>
#include <string.h>

typedef struct { const char *name,*head,*part,*tail; } kind;
static const kind kinds[]={
    {"paragraphs","","Plain words of a paragraph, with *style*, `code` and [links](#a) in them, as any text has. And a second sentence to fill it.\n\n",""},
    {"one paragraph","","words of one paragraph without an end, ",""},
    {"accented paragraph","","programa\xc3\xa7\xc3\xa3o r\xc3\xa1pida n\xc3\xa3o \xc3\xa9 \xe2\x80\x9c" "f\xc3\xa1" "cil\xe2\x80\x9d, ",""},
    {"styled paragraph","","a *b* **c** `d` [e](#f) ",""},
    {"one word","","unbreakable",""},
    {"Arabic paragraph","","\xd9\x85\xd8\xb1\xd8\xad\xd8\xa8\xd8\xa7 \xd8\xa8\xd9\x83 ",""},
    {"Cyrillic paragraph","","\xd0\xb1\xd0\xbe\xd0\xbb\xd1\x8c\xd1\x88\xd0\xbe\xd0\xb9 \xd1\x82\xd0\xb5\xd0\xba\xd1\x81\xd1\x82 ",""},
    {"CJK paragraph","","\xe6\xbc\xa2\xe5\xad\x97",""},
    {"combining marks","a","\xcc\x81",""},
    {"code lines","~~~c\n","    if(x) { call(x, \"text\"); } /* comment */\n","~~~\n"},
    {"one code line","~~~\n","int x; ","\n~~~\n"},
    {"table","| a | b | c |\n|---|---|---|\n","| some words | `code` here | 123 |\n",""},
    {"one table cell","| a |\n|---|\n| ","words in a cell ","|\n"},
    {"list","","- an item with some text\n",""},
    {"line breaks","","short\\\n","end"},
};
/* head, then part again and again up to this many bytes, then tail. */
static char *kind_text(const kind *k,size_t size,size_t *length)
{
    size_t h=strlen(k->head),p=strlen(k->part),t=strlen(k->tail),n=size/p,j;
    char *md=malloc(h+n*p+t+1);
    if(!md) return NULL;
    memcpy(md,k->head,h); for(j=0;j<n;j++) memcpy(md+h+j*p,k->part,p);
    memcpy(md+h+n*p,k->tail,t+1); *length=h+n*p+t; return md;
}
#endif
