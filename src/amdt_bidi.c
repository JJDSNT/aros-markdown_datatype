#include "amdt_bidi.h"
#include "amdt_grow.h"
#include <SheenBidi.h>
#include <stdlib.h>

struct amdt_bidi {
    SBAlgorithmRef algorithm;
    uint32_t *codepoints,*offsets;
    amdt_bidi_scalar *scalars;
    amdt_bidi_paragraph *paragraphs;
    SBParagraphRef *refs;
    uint32_t count,paragraph_count,paragraph_cap,ref_cap;
};
struct amdt_bidi_line {
    amdt_bidi_run *runs;
    uint32_t count;
};

static int decode(const unsigned char *s,size_t n,uint32_t *cp,size_t *used)
{
    unsigned char c=s[0];
    size_t k,j;
    uint32_t v,minimum;
    if(c<0x80) { *cp=c; *used=1; return 1; }
    if(c>=0xc2 && c<=0xdf) { k=2; v=c&31u; minimum=0x80; }
    else if(c>=0xe0 && c<=0xef) { k=3; v=c&15u; minimum=0x800; }
    else if(c>=0xf0 && c<=0xf4) { k=4; v=c&7u; minimum=0x10000; }
    else return 0;
    if(n<k) return 0;
    for(j=1;j<k;j++) {
        if((s[j]&0xc0u)!=0x80u) return 0;
        v=(v<<6)|(s[j]&63u);
    }
    if(v<minimum || v>0x10ffff || (v>=0xd800 && v<=0xdfff)) return 0;
    *cp=v; *used=k; return 1;
}
static uint8_t removed(SBBidiType t)
{
    return (uint8_t)(t==SBBidiTypeBN || t==SBBidiTypeLRE || t==SBBidiTypeRLE ||
                     t==SBBidiTypeLRO || t==SBBidiTypeRLO || t==SBBidiTypePDF);
}
void amdt_bidi_free(amdt_bidi *a)
{
    uint32_t i;
    if(!a) return;
    if(a->refs) for(i=0;i<a->paragraph_count;i++) SBParagraphRelease(a->refs[i]);
    if(a->algorithm) SBAlgorithmRelease(a->algorithm);
    free(a->refs); free(a->paragraphs); free(a->offsets);
    free(a->scalars); free(a->codepoints); free(a);
}
/* Characters that leave a left-to-right paragraph at level 0: no right-to-left
 * letter, Arabic digit, format character, separator or control. The test
 * compares every Unicode character with the algorithm. */
static int plain(uint32_t cp)
{
    return cp==9 || (cp>=0x20 && cp<0x7f) || (cp>=0xa0 && cp<0x590 && cp!=0xad) ||
           (cp>=0x900 && cp<0x180b) || (cp>=0x2010 && cp<0x2028) || (cp>=0x2030 && cp<0x205f) ||
           (cp>=0x2190 && cp<0xd800);
}
amdt_status amdt_bidi_build(const char *s,size_t n,amdt_bidi_direction dir,amdt_bidi **out)
{
    static const SBLevel bases[]={SBLevelDefaultLTR,SBLevelDefaultRTL,0,1};
    amdt_bidi *a;
    amdt_status status=AMDT_OUT_OF_MEMORY;
    size_t pos=0,used;
    uint32_t i;
    int ltr=dir==AMDT_BIDI_AUTO_LTR || dir==AMDT_BIDI_LTR;
    SBCodepointSequence seq;
    const SBBidiType *types;
    if(!out) return AMDT_INVALID_ARGUMENT;
    *out=NULL;
    if((!s && n) || (unsigned)dir>=sizeof(bases)/sizeof(bases[0])) return AMDT_INVALID_ARGUMENT;
    if(n>AMDT_SPAN_LIMIT) return AMDT_LIMIT;
    a=calloc(1,sizeof(*a));
    if(!a) return AMDT_OUT_OF_MEMORY;
    if(!n) { *out=a; return AMDT_OK; }
    a->codepoints=malloc(n*sizeof(*a->codepoints));
    a->offsets=malloc((n+1)*sizeof(*a->offsets));
    a->scalars=malloc(n*sizeof(*a->scalars));
    if(!a->codepoints || !a->offsets || !a->scalars) goto fail;
    while(pos<n) {
        i=a->count;
        if(!decode((const unsigned char *)s+pos,n-pos,&a->codepoints[i],&used)) {
            status=AMDT_INVALID_UTF8; goto fail;
        }
        a->offsets[i]=(uint32_t)pos;
        a->scalars[i].offset=(uint32_t)pos;
        a->scalars[i].length=(uint32_t)used;
        a->scalars[i].level=0; a->scalars[i].removed=0;
        ltr=ltr && plain(a->codepoints[i]);
        a->count++; pos+=used;
    }
    a->offsets[a->count]=(uint32_t)n;
    if(ltr) { /* what the algorithm would find, without it: refs stays NULL */
        amdt_bidi_paragraph *p=a->paragraphs=calloc(1,sizeof(*p));
        if(!p) goto fail;
        p->length=(uint32_t)n; p->scalar_count=a->count; a->paragraph_count=1;
        *out=a; return AMDT_OK;
    }
    seq.stringEncoding=SBStringEncodingUTF32;
    seq.stringBuffer=a->codepoints; seq.stringLength=a->count;
    a->algorithm=SBAlgorithmCreate(&seq);
    if(!a->algorithm) goto fail;
    types=SBAlgorithmGetBidiTypesPtr(a->algorithm);
    i=0;
    while(i<a->count) {
        SBUInteger len,sep;
        SBParagraphRef ref;
        const SBLevel *levels;
        amdt_bidi_paragraph *p;
        uint32_t j;
        status=amdt_grow(&a->paragraphs,&a->paragraph_cap,a->paragraph_count,a->count,sizeof(*a->paragraphs));
        if(status==AMDT_OK)
            status=amdt_grow(&a->refs,&a->ref_cap,a->paragraph_count,a->count,sizeof(*a->refs));
        if(status!=AMDT_OK) goto fail;
        status=AMDT_OUT_OF_MEMORY;
        SBAlgorithmGetParagraphBoundary(a->algorithm,i,a->count-i,&len,&sep);
        if(!len || len>a->count-i || sep>len) { status=AMDT_RENDER_ERROR; goto fail; }
        ref=SBAlgorithmCreateParagraph(a->algorithm,i,len,bases[dir]);
        if(!ref) goto fail;
        a->refs[a->paragraph_count]=ref;
        p=&a->paragraphs[a->paragraph_count++];
        if(SBParagraphGetOffset(ref)!=i || SBParagraphGetLength(ref)!=len) {
            status=AMDT_RENDER_ERROR; goto fail;
        }
        p->offset=a->offsets[i]; p->length=a->offsets[i+len]-p->offset;
        p->first_scalar=i; p->scalar_count=(uint32_t)len;
        p->separator_bytes=a->offsets[i+len]-a->offsets[i+len-sep];
        p->base_level=SBParagraphGetBaseLevel(ref);
        levels=SBParagraphGetLevelsPtr(ref);
        for(j=0;j<len;j++) {
            a->scalars[i+j].level=levels[j];
            a->scalars[i+j].removed=removed(types[i+j]);
        }
        i+=(uint32_t)len;
    }
    *out=a; return AMDT_OK;
fail:
    amdt_bidi_free(a); return status;
}
amdt_status amdt_bidi_build_display(const amdt_display *d,amdt_bidi_direction dir,amdt_bidi **out)
{
    amdt_view v;
    if(!out) return AMDT_INVALID_ARGUMENT;
    *out=NULL;
    if(!d) return AMDT_INVALID_ARGUMENT;
    v=amdt_display_text(d);
    return amdt_bidi_build(v.data,v.length,dir,out);
}
int amdt_bidi_plain(const amdt_bidi *a) { return a && !a->refs; }
uint32_t amdt_bidi_paragraph_count(const amdt_bidi *a) { return a?a->paragraph_count:0; }
uint32_t amdt_bidi_scalar_count(const amdt_bidi *a) { return a?a->count:0; }
const amdt_bidi_paragraph *amdt_bidi_get_paragraph(const amdt_bidi *a,uint32_t i)
{ return a && i<a->paragraph_count?&a->paragraphs[i]:NULL; }
const amdt_bidi_scalar *amdt_bidi_get_scalar(const amdt_bidi *a,uint32_t i)
{ return a && i<a->count?&a->scalars[i]:NULL; }
static uint32_t boundary(const amdt_bidi *a,uint32_t byte)
{
    uint32_t lo=0,hi=a->count;
    while(lo<hi) {
        uint32_t mid=lo+(hi-lo)/2;
        if(a->offsets[mid]<byte) lo=mid+1; else hi=mid;
    }
    return a->offsets[lo]==byte?lo:AMDT_NONE;
}
void amdt_bidi_line_free(amdt_bidi_line *l)
{ if(l) { free(l->runs); free(l); } }
amdt_status amdt_bidi_build_line(const amdt_bidi *a,uint32_t paragraph,uint32_t offset,
                                 uint32_t length,amdt_bidi_line **out)
{
    const amdt_bidi_paragraph *p;
    amdt_bidi_line *l=NULL;
    SBLineRef ref=NULL;
    const SBRun *runs;
    unsigned char *seen=NULL;
    SBUInteger n,i;
    uint32_t first,end;
    amdt_status status=AMDT_OUT_OF_MEMORY;
    if(!out) return AMDT_INVALID_ARGUMENT;
    *out=NULL;
    p=amdt_bidi_get_paragraph(a,paragraph);
    if(!p || !length || offset<p->offset || offset>p->offset+p->length ||
        length>p->offset+p->length-offset) return AMDT_INVALID_ARGUMENT;
    first=boundary(a,offset); end=boundary(a,offset+length);
    if(first==AMDT_NONE || end==AMDT_NONE) return AMDT_INVALID_ARGUMENT;
    if(!a->refs) {
        l=calloc(1,sizeof(*l));
        if(l) l->runs=calloc(1,sizeof(*l->runs));
        if(!l || !l->runs) goto fail;
        l->count=1; l->runs->offset=offset; l->runs->length=length;
        l->runs->first_scalar=first; l->runs->scalar_count=end-first;
        *out=l; return AMDT_OK;
    }
    ref=SBParagraphCreateLine(a->refs[paragraph],first,end-first);
    if(!ref) goto fail;
    n=SBLineGetRunCount(ref);
    if(!n || n>end-first) { status=AMDT_RENDER_ERROR; goto fail; }
    l=calloc(1,sizeof(*l));
    if(!l) goto fail;
    l->runs=malloc(n*sizeof(*l->runs)); seen=calloc(end-first,1);
    if(!l->runs || !seen) goto fail;
    runs=SBLineGetRunsPtr(ref);
    for(i=0;i<n;i++) {
        SBUInteger start=runs[i].offset,len=runs[i].length,j;
        amdt_bidi_run *r=&l->runs[i];
        if(start<first || start>=end || !len || len>end-start) {
            status=AMDT_RENDER_ERROR; goto fail;
        }
        for(j=start;j<start+len;j++) if(seen[j-first]++) {
            status=AMDT_RENDER_ERROR; goto fail;
        }
        r->offset=a->offsets[start]; r->length=a->offsets[start+len]-r->offset;
        r->first_scalar=(uint32_t)start; r->scalar_count=(uint32_t)len;
        r->level=runs[i].level;
    }
    for(i=0;i<end-first;i++) if(!seen[i]) { status=AMDT_RENDER_ERROR; goto fail; }
    l->count=(uint32_t)n;
    free(seen); SBLineRelease(ref); *out=l; return AMDT_OK;
fail:
    free(seen); if(ref) SBLineRelease(ref); amdt_bidi_line_free(l); return status;
}
uint32_t amdt_bidi_run_count(const amdt_bidi_line *l) { return l?l->count:0; }
const amdt_bidi_run *amdt_bidi_get_run(const amdt_bidi_line *l,uint32_t i)
{ return l && i<l->count?&l->runs[i]:NULL; }
