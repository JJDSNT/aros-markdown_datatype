#include "amdt_bidi.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <ctype.h>

#define MAX_SCALARS 4096u
static size_t encode(uint32_t v,char *s)
{
    if(v<0x80) { s[0]=(char)v; return 1; }
    if(v<0x800) { s[0]=(char)(0xc0|(v>>6)); s[1]=(char)(0x80|(v&63)); return 2; }
    if(v<0x10000) {
        s[0]=(char)(0xe0|(v>>12)); s[1]=(char)(0x80|((v>>6)&63)); s[2]=(char)(0x80|(v&63)); return 3;
    }
    s[0]=(char)(0xf0|(v>>18)); s[1]=(char)(0x80|((v>>12)&63));
    s[2]=(char)(0x80|((v>>6)&63)); s[3]=(char)(0x80|(v&63)); return 4;
}
static size_t numbers(char *p,int radix,int allow_x,int *values)
{
    size_t count=0;
    while(*p) {
        char *end;
        long v;
        if(isspace((unsigned char)*p)) { p++; continue; }
        assert(count<MAX_SCALARS);
        if(allow_x && *p=='x') { v=-1; end=p+1; }
        else {
            v=strtol(p,&end,radix);
            assert(end!=p && v>=0 && v<=0x10ffff);
        }
        assert(!*end || isspace((unsigned char)*end));
        values[count++]=(int)v; p=end;
    }
    return count;
}
static int corpus(const char *path)
{
    FILE *f=fopen(path,"r");
    char line[65536],utf8[4*MAX_SCALARS];
    unsigned line_no=0,cases=0,failed=0;
    assert(f);
    while(fgets(line,sizeof(line),f)) {
        char *fields[5],*p,*comment;
        int cps[MAX_SCALARS],levels[MAX_SCALARS],order[MAX_SCALARS],temp[MAX_SCALARS];
        size_t count,n=0,norder,i,j,visual=0;
        amdt_bidi *a=NULL;
        amdt_bidi_line *l=NULL;
        const amdt_bidi_paragraph *para;
        int ok=1,dir,base;
        line_no++;
        assert(strchr(line,'\n') || feof(f));
        comment=strchr(line,'#'); if(comment) *comment=0;
        p=line; while(isspace((unsigned char)*p)) p++;
        if(!*p) continue;
        fields[0]=p;
        for(i=0;i<4;i++) { p=strchr(p,';'); assert(p); *p++=0; fields[i+1]=p; }
        assert(!strchr(fields[4],';'));
        count=numbers(fields[0],16,0,cps);
        assert(count>0 && numbers(fields[1],10,0,temp)==1); dir=temp[0]; assert(dir<=2);
        assert(numbers(fields[2],10,0,temp)==1); base=temp[0];
        assert(numbers(fields[3],10,1,levels)==count);
        norder=numbers(fields[4],10,0,order);
        for(i=0;i<count;i++) n+=encode((uint32_t)cps[i],utf8+n);
        cases++;
        if(amdt_bidi_build(utf8,n,dir==0?AMDT_BIDI_LTR:dir==1?AMDT_BIDI_RTL:AMDT_BIDI_AUTO_LTR,&a)!=AMDT_OK) { ok=0; goto done; }
        para=amdt_bidi_get_paragraph(a,0);
        if(amdt_bidi_paragraph_count(a)!=1 || amdt_bidi_scalar_count(a)!=count || !para || para->base_level!=base) { ok=0; goto done; }
        if(amdt_bidi_build_line(a,0,0,(uint32_t)n,&l)!=AMDT_OK) { ok=0; goto done; }
        for(i=0;i<amdt_bidi_run_count(l);i++) {
            const amdt_bidi_run *r=amdt_bidi_get_run(l,(uint32_t)i);
            for(j=0;j<r->scalar_count;j++) {
                uint32_t k=r->first_scalar+((r->level&1)?r->scalar_count-1-(uint32_t)j:(uint32_t)j);
                const amdt_bidi_scalar *s=amdt_bidi_get_scalar(a,k);
                if(s->removed!=(levels[k]<0)) ok=0;
                if(levels[k]>=0) {
                    if(r->level!=levels[k] || visual>=norder || order[visual]!=(int)k) ok=0;
                    visual++;
                }
            }
        }
        if(visual!=norder) ok=0;
done:
        if(!ok) { if(failed<30) fprintf(stderr,"BidiCharacterTest mismatch at line %u\n",line_no); failed++; }
        amdt_bidi_line_free(l); amdt_bidi_free(a);
    }
    assert(!ferror(f)); fclose(f);
    printf("BidiCharacterTest: %u/%u passed (%u failures)\n",cases-failed,cases,failed);
    return failed || cases!=91707u;
}
static void contracts(void)
{
    amdt_bidi *a=NULL;
    amdt_bidi_line *l=NULL;
    const amdt_bidi_paragraph *p;
    const amdt_bidi_scalar *sc;
    const amdt_bidi_run *r;
    const char mixed[]="abc \xd7\x90\xd7\x91 12\r\n\xd8\xa7!";
    char *big=malloc(AMDT_BIDI_MAX_BYTES+1);
    assert(big);
    assert(amdt_bidi_build(NULL,0,AMDT_BIDI_AUTO_LTR,&a)==AMDT_OK);
    assert(amdt_bidi_paragraph_count(a)==0 && !amdt_bidi_get_scalar(a,0));
    amdt_bidi_free(a);
    assert(amdt_bidi_build(NULL,1,AMDT_BIDI_LTR,&a)==AMDT_INVALID_ARGUMENT && !a);
    assert(amdt_bidi_build("",0,(amdt_bidi_direction)99,&a)==AMDT_INVALID_ARGUMENT && !a);
    assert(amdt_bidi_build("\xc0\x80",2,AMDT_BIDI_LTR,&a)==AMDT_INVALID_UTF8 && !a);
    assert(amdt_bidi_build("\xed\xa0\x80",3,AMDT_BIDI_LTR,&a)==AMDT_INVALID_UTF8 && !a);
    assert(amdt_bidi_build("\xf4\x90\x80\x80",4,AMDT_BIDI_LTR,&a)==AMDT_INVALID_UTF8 && !a);
    assert(amdt_bidi_build("\xf0\x9f",2,AMDT_BIDI_LTR,&a)==AMDT_INVALID_UTF8 && !a);
    assert(amdt_bidi_build(big,AMDT_BIDI_MAX_BYTES+1,AMDT_BIDI_LTR,&a)==AMDT_LIMIT && !a);
    memset(big,'\n',AMDT_BIDI_MAX_PARAGRAPHS+1);
    assert(amdt_bidi_build(big,AMDT_BIDI_MAX_PARAGRAPHS+1,AMDT_BIDI_LTR,&a)==AMDT_LIMIT && !a);
    memset(big,'a',AMDT_BIDI_MAX_BYTES);
    assert(amdt_bidi_build(big,AMDT_BIDI_MAX_BYTES,AMDT_BIDI_LTR,&a)==AMDT_OK);
    assert(amdt_bidi_scalar_count(a)==AMDT_BIDI_MAX_BYTES);
    assert(amdt_bidi_build_line(a,0,0,AMDT_BIDI_MAX_BYTES,&l)==AMDT_OK);
    assert(amdt_bidi_run_count(l)==1);
    amdt_bidi_line_free(l); amdt_bidi_free(a);
    memset(big,'\n',AMDT_BIDI_MAX_PARAGRAPHS);
    assert(amdt_bidi_build(big,AMDT_BIDI_MAX_PARAGRAPHS,AMDT_BIDI_LTR,&a)==AMDT_OK);
    assert(amdt_bidi_paragraph_count(a)==AMDT_BIDI_MAX_PARAGRAPHS);
    amdt_bidi_free(a);
    free(big);
    assert(amdt_bidi_build("\xe2\x80\xaa\xe2\x80\xac",6,AMDT_BIDI_LTR,&a)==AMDT_OK);
    assert(amdt_bidi_get_scalar(a,0)->removed && amdt_bidi_get_scalar(a,1)->removed);
    assert(amdt_bidi_build_line(a,0,0,6,&l)==AMDT_OK);
    amdt_bidi_line_free(l); amdt_bidi_free(a);
    assert(amdt_bidi_build(mixed,sizeof(mixed)-1,AMDT_BIDI_AUTO_LTR,&a)==AMDT_OK);
    assert(amdt_bidi_paragraph_count(a)==2);
    p=amdt_bidi_get_paragraph(a,0);
    assert(p->base_level==0 && p->separator_bytes==2 && p->offset==0 && p->length==13);
    p=amdt_bidi_get_paragraph(a,1);
    assert(p->base_level==1 && p->offset==13 && p->length==3);
    sc=amdt_bidi_get_scalar(a,4);
    assert(sc->offset==4 && sc->length==2 && sc->level==1);
    assert(amdt_bidi_build_line(a,0,5,1,&l)==AMDT_INVALID_ARGUMENT && !l);
    assert(amdt_bidi_build_line(a,0,0,14,&l)==AMDT_INVALID_ARGUMENT && !l);
    assert(amdt_bidi_build_line(a,1,13,0,&l)==AMDT_INVALID_ARGUMENT && !l);
    assert(amdt_bidi_build_line(a,1,13,3,&l)==AMDT_OK);
    amdt_bidi_free(a);
    r=amdt_bidi_get_run(l,0); assert(r && r->offset==13 && r->length==3 && r->level==1);
    amdt_bidi_line_free(l);
    /* L1 trailing spaces reset to paragraph level on a soft-wrapped line,
     * without recalculating the paragraph direction or its embeddings. */
    assert(amdt_bidi_build("\xd7\x90 \xd7\x91",5,AMDT_BIDI_LTR,&a)==AMDT_OK);
    assert(amdt_bidi_get_scalar(a,1)->level==1);
    assert(amdt_bidi_build_line(a,0,0,3,&l)==AMDT_OK);
    assert(amdt_bidi_run_count(l)==2);
    r=amdt_bidi_get_run(l,1); assert(r->offset==2 && r->length==1 && r->level==0);
    amdt_bidi_line_free(l); amdt_bidi_free(a);
    assert(amdt_bidi_build("123",3,AMDT_BIDI_AUTO_RTL,&a)==AMDT_OK);
    assert(amdt_bidi_get_paragraph(a,0)->base_level==1);
    amdt_bidi_free(a);
    puts("Bidi bounds, UTF-8, paragraphs, ownership and line L1 passed");
}
static void projection(void)
{
    const char md[]="AROS [\xd7\xa9**\xd7\x9c**\xd7\x95\xd7\x9d](#) 123  \n\xd8\xa7.";
    amdt_document *doc=NULL;
    amdt_display *d=NULL;
    amdt_bidi *a=NULL;
    amdt_bidi_line *l=NULL;
    uint32_t block,i;
    int found=0;
    amdt_view v;
    assert(amdt_parse(md,sizeof(md)-1,NULL,&doc)==AMDT_OK);
    block=amdt_get_node(doc,0)->first_child;
    assert(amdt_display_build(doc,block,NULL,&d)==AMDT_OK);
    v=amdt_display_text(d);
    assert(v.length==21);
    assert(amdt_bidi_build_display(d,AMDT_BIDI_AUTO_LTR,&a)==AMDT_OK);
    assert(amdt_bidi_paragraph_count(a)==2);
    assert(amdt_bidi_build_line(a,0,0,amdt_bidi_get_paragraph(a,0)->length,&l)==AMDT_OK);
    for(i=0;i<amdt_bidi_run_count(l);i++) {
        const amdt_bidi_run *r=amdt_bidi_get_run(l,i);
        amdt_selection sel;
        assert(amdt_display_selection(d,r->offset,r->offset+r->length,&sel)==AMDT_OK);
        if(r->level&1) {
            uint32_t j;
            for(j=0;j<amdt_display_run_count(d);j++) {
                const amdt_display_run *dr=amdt_display_get_run(d,j);
                if(dr->link!=AMDT_NONE && dr->offset<r->offset+r->length &&
                    dr->offset+dr->length>r->offset) found++;
            }
        }
    }
    assert(found>=3);
    amdt_bidi_line_free(l); amdt_bidi_free(a); amdt_display_free(d); amdt_free(doc);
    puts("Bidi logical projection across linked style runs passed");
}
int main(int argc,char **argv)
{
    assert(argc==2);
    contracts(); projection();
    return corpus(argv[1]);
}
