/* Research probe for MD4C v0.6.0. See docs/research/0001-native-markdown-datatype.md. */
#include "md4c.h"
#include <stdio.h>
#include <string.h>
#include <assert.h>
struct probe {
    unsigned blocks[64], spans[64], texts[64], task, calls;
    int bdepth, sdepth, abort;
};
static int eb(MD_BLOCKTYPE t, void *detail, void *u) {
    struct probe *p=u; assert((unsigned)t<64); p->blocks[t]++; p->bdepth++;
    if(t==MD_BLOCK_LI && ((MD_BLOCK_LI_DETAIL*)detail)->is_task) p->task++;
    return 0;
}
static int lb(MD_BLOCKTYPE t, void *detail, void *u) {
    struct probe *p=u; (void)t;(void)detail; assert(p->bdepth>0); p->bdepth--; return 0;
}
static int es(MD_SPANTYPE t, void *detail, void *u) {
    struct probe *p=u; (void)detail; assert((unsigned)t<64); p->spans[t]++; p->sdepth++; return 0;
}
static int ls(MD_SPANTYPE t, void *detail, void *u) {
    struct probe *p=u; (void)t;(void)detail; assert(p->sdepth>0); p->sdepth--; return 0;
}
static int tx(MD_TEXTTYPE t,const MD_CHAR *s,MD_SIZE n,void *u){
    struct probe *p=u;(void)s;(void)n;assert((unsigned)t<64);p->texts[t]++;p->calls++;
    return p->abort ? 77 : 0;
}
static int parse(struct probe *p,const char *s,unsigned n,unsigned flags){
    MD_PARSER parser={0}; parser.flags=flags;parser.enter_block=eb;parser.leave_block=lb;
    parser.enter_span=es;parser.leave_span=ls;parser.text=tx;
    return md_parse(s,n,&parser,p);
}
int main(void){
    const char input[]="# Título\r\n\r\n**forte** e *ênfase*, `código` &amp; [link](doc.md) ![fig](a.png).\n\n> citação\n\n- [x] tarefa\n\n|a|b|\n|-|-|\n|1|2|\n\n~~risco~~\n\n<div>raw</div>\n";
    unsigned flags=MD_FLAG_TABLES|MD_FLAG_STRIKETHROUGH|MD_FLAG_TASKLISTS|MD_FLAG_PERMISSIVEAUTOLINKS|MD_FLAG_NOHTML;
    struct probe p={0}; assert(parse(&p,input,strlen(input),flags)==0);
    assert(p.bdepth==0 && p.sdepth==0);
    assert(p.blocks[MD_BLOCK_H]==1 && p.blocks[MD_BLOCK_QUOTE]==1 && p.blocks[MD_BLOCK_TABLE]==1 && p.task==1);
    assert(p.spans[MD_SPAN_STRONG]==1 && p.spans[MD_SPAN_EM]==1 && p.spans[MD_SPAN_CODE]==1);
    assert(p.spans[MD_SPAN_A]==1 && p.spans[MD_SPAN_IMG]==1 && p.spans[MD_SPAN_DEL]==1);
    assert(p.texts[MD_TEXT_ENTITY]>0 && p.texts[MD_TEXT_HTML]==0);
    printf("PASS callbacks: heading, quote, table, task, strong, emphasis, code, link, image, strikethrough, entity; raw HTML disabled\n");
    p=(struct probe){0}; assert(parse(&p,"",0,flags)==0 && p.bdepth==0 && p.sdepth==0); puts("PASS empty input");
    p=(struct probe){0}; p.abort=1; assert(parse(&p,input,strlen(input),flags)==77); puts("PASS callback cancellation");
    p=(struct probe){0}; const char bom[]="\xef\xbb\xbf# Heading\n";
    assert(parse(&p,bom,strlen(bom),flags)==0); printf("Probe UTF-8 BOM: headings=%u (without wrapper normalization)\n",p.blocks[MD_BLOCK_H]);
    return 0;
}
