/* The IFF FTXT that markdown.datatype must make of a whole document:
 *   host_ftxt FILE > FTXT */
#include "amdt_selection.h"
#include "amdt_textrows.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void number(size_t n)
{
    putchar((int)(n>>24&255)); putchar((int)(n>>16&255)); putchar((int)(n>>8&255)); putchar((int)(n&255));
}
static void chunk(const char *id,const char *s,size_t n)
{
    fputs(id,stdout); number(n); fwrite(s,1,n,stdout); if(n&1) putchar(0);
}
int main(int argc,char **argv)
{
    static char source[8u<<20];
    amdt_document *doc; amdt_selection all; char *text,*latin; size_t n,m;
    FILE *f=argc==2?fopen(argv[1],"rb"):NULL;
    if(!f) return 2;
    n=fread(source,1,sizeof(source),f); fclose(f);
    if(amdt_text_parse(source,n,&doc)!=AMDT_OK || amdt_selection_all(doc,&all)!=AMDT_OK || !all.document ||
       amdt_selection_copy(doc,&all,NULL,0,&n)!=AMDT_OK || !(text=malloc(n+1)) || !(latin=malloc(2*n+1)) ||
       amdt_selection_copy(doc,&all,text,n+1,&n)!=AMDT_OK) return 1;
    m=amdt_text_latin1(text,n,latin);
    fputs("FORM",stdout); number(4+8+m+(m&1)+8+n+(n&1)); fputs("FTXT",stdout);
    chunk("CHRS",latin,m); chunk("UTF8",text,n);
    free(text); free(latin); amdt_free(doc);
    return 0;
}
