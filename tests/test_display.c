#include "amdt_display.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if(!(x)) { fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while(0)
#define RUN(f) do { f(); puts("PASS " #f); ++groups; } while(0)

static amdt_document *parse_n(const char *s,size_t n,int gfm)
{
    amdt_options o;
    amdt_document *d=NULL;
    amdt_options_init(&o); o.gfm=gfm;
    CHECK(amdt_parse(s,n,&o,&d)==AMDT_OK && d); return d;
}
static amdt_document *parse(const char *s) { return parse_n(s,strlen(s),1); }
static int scope(amdt_kind k)
{ return k==AMDT_PARAGRAPH || k==AMDT_HEADING || k==AMDT_TABLE_HEADER || k==AMDT_TABLE_CELL; }
static amdt_display *build(const amdt_document *d,uint32_t block)
{
    amdt_display *p=NULL;
    CHECK(amdt_display_build(d,block,NULL,&p)==AMDT_OK && p);
    CHECK(amdt_display_document(p)==d && amdt_display_block(p)==block);
    return p;
}
static void expect(const amdt_display *p,const char *s)
{
    amdt_view v=amdt_display_text(p);
    CHECK(v.length==strlen(s) && !memcmp(v.data,s,v.length) && !v.data[v.length]);
}
static int eq(amdt_caret a,amdt_caret b) { return a.node==b.node && a.offset==b.offset; }
static void roundtrip(const amdt_display *p)
{
    amdt_view v=amdt_display_text(p);
    uint32_t i,j=0,x;
    amdt_caret caret;
    for(i=0;i<amdt_display_run_count(p);++i) {
        const amdt_display_run *r=amdt_display_get_run(p,i);
        CHECK(r && r->length && r->offset==j);
        j+=r->length;
        CHECK(amdt_display_from_semantic(p,r->start,AMDT_DISPLAY_BEFORE,&x)==AMDT_OK && x==r->offset);
        CHECK(amdt_display_from_semantic(p,r->end,AMDT_DISPLAY_AFTER,&x)==AMDT_OK && x==j);
    }
    CHECK(j==v.length && !amdt_display_get_run(p,i));
    for(i=0;i<=v.length;++i) {
        unsigned a;
        if(i<v.length && ((unsigned char)v.data[i]&0xc0u)==0x80u) continue;
        if(!v.length) {
            CHECK(amdt_display_to_semantic(p,0,AMDT_DISPLAY_AFTER,&caret)==AMDT_INVALID_ARGUMENT);
            continue;
        }
        for(a=0;a<2;++a) {
            CHECK(amdt_display_to_semantic(p,i,(amdt_display_affinity)a,&caret)==AMDT_OK);
            CHECK(amdt_display_from_semantic(p,caret,(amdt_display_affinity)a,&x)==AMDT_OK && x==i);
        }
    }
}
static void collapsed_multileaf(void)
{
    amdt_document *d=parse("A[  ](#)\n[ B](#)");
    amdt_display *p=build(d,1);
    const amdt_display_run *r;
    amdt_caret a,b,sentinel={99,99};
    amdt_selection range;
    char buf[16]; size_t n;
    uint32_t off;
    expect(p,"A B"); CHECK(amdt_display_run_count(p)==3);
    r=amdt_display_get_run(p,1);
    CHECK(r->flags==AMDT_DISPLAY_SPACE && eq(r->start,(amdt_caret){4,0}) &&
          eq(r->end,(amdt_caret){7,1}) && r->link==3 && (r->style.flags&AMDT_STYLE_LINK));
    CHECK(amdt_display_to_semantic(p,1,AMDT_DISPLAY_BEFORE,&a)==AMDT_OK && eq(a,(amdt_caret){2,1}));
    CHECK(amdt_display_to_semantic(p,1,AMDT_DISPLAY_AFTER,&a)==AMDT_OK && eq(a,r->start));
    CHECK(amdt_display_to_semantic(p,2,AMDT_DISPLAY_BEFORE,&b)==AMDT_OK && eq(b,r->end));
    CHECK(amdt_display_from_semantic(p,(amdt_caret){4,1},AMDT_DISPLAY_BEFORE,&off)==AMDT_OK && off==1);
    CHECK(amdt_display_from_semantic(p,(amdt_caret){4,1},AMDT_DISPLAY_AFTER,&off)==AMDT_OK && off==2);
    CHECK(amdt_display_from_semantic(p,(amdt_caret){5,0},AMDT_DISPLAY_BEFORE,&off)==AMDT_OK && off==1);
    CHECK(amdt_display_from_semantic(p,(amdt_caret){5,1},AMDT_DISPLAY_AFTER,&off)==AMDT_OK && off==2);
    CHECK(amdt_display_selection(p,1,2,&range)==AMDT_OK && eq(range.start,r->start) && eq(range.end,r->end));
    CHECK(amdt_selection_copy(d,&range,buf,sizeof(buf),&n)==AMDT_OK && n==1 && !strcmp(buf," "));
    CHECK(amdt_display_selection(p,0,3,&range)==AMDT_OK);
    CHECK(amdt_selection_copy(d,&range,buf,sizeof(buf),&n)==AMDT_OK && !strcmp(buf,"A B"));
    CHECK(amdt_display_selection(p,1,1,&range)==AMDT_OK && eq(range.start,range.end));
    CHECK(amdt_display_to_semantic(p,4,AMDT_DISPLAY_AFTER,&sentinel)==AMDT_INVALID_ARGUMENT && sentinel.node==99);
    roundtrip(p); amdt_display_free(p); amdt_free(d);
}

static void trim_and_hard_break(void)
{
    amdt_document *d=parse("[ ](#)A[ ](#)  \n[ ](#)B[ ](#)");
    amdt_display *p=build(d,1);
    uint32_t i,hard=0,offset;
    expect(p,"A\nB"); CHECK(amdt_display_run_count(p)==3);
    for(i=0;i<amdt_display_run_count(p);++i) {
        const amdt_display_run *r=amdt_display_get_run(p,i);
        if(r->flags&AMDT_DISPLAY_HARD) {
            CHECK(r->length==1 && r->start.node==r->end.node && !r->start.offset && r->end.offset==1);
            CHECK(amdt_get_node(d,r->start.node)->kind==AMDT_HARD_BREAK); ++hard;
        }
    }
    CHECK(hard==1);
    CHECK(amdt_display_from_semantic(p,(amdt_caret){3,0},AMDT_DISPLAY_AFTER,&offset)==AMDT_OK && offset==0);
    for(i=amdt_node_count(d)-1;i>0;--i)
        if(amdt_get_node(d,i)->kind==AMDT_TEXT) {
            CHECK(amdt_display_from_semantic(p,(amdt_caret){i,1},AMDT_DISPLAY_BEFORE,&offset)==AMDT_OK && offset==3);
            break;
        }
    roundtrip(p); amdt_display_free(p); amdt_free(d);
    d=parse("[ ](#)"); p=build(d,1); expect(p,"");
    CHECK(!amdt_display_run_count(p));
    CHECK(amdt_display_from_semantic(p,(amdt_caret){3,1},AMDT_DISPLAY_AFTER,&offset)==AMDT_OK && offset==0);
    roundtrip(p); amdt_display_free(p); amdt_free(d);
}

static void style_literal_and_entities(void)
{
    amdt_document *d=parse("# título **forte *itálico*** ~~risco~~ [link](#) ![alt](x) `a  b\tc` &amp; <b>raw</b> a&nbsp;b");
    amdt_display *p=build(d,1);
    uint32_t i,seen=0;
    amdt_view v=amdt_display_text(p);
    expect(p,"título forte itálico risco link alt a  b\tc & <b>raw</b> a\xc2\xa0" "b");
    for(i=0;i<amdt_display_run_count(p);++i) {
        const amdt_display_run *r=amdt_display_get_run(p,i);
        CHECK(r->style.heading_level==1);
        if(r->flags&AMDT_DISPLAY_LITERAL) {
            CHECK(r->style.flags&AMDT_STYLE_CODE);
            CHECK(r->length==strlen("a  b\tc") && !memcmp(v.data+r->offset,"a  b\tc",r->length)); seen|=1;
        }
        if((r->style.flags&(AMDT_STYLE_STRONG|AMDT_STYLE_EMPHASIS))==
           (AMDT_STYLE_STRONG|AMDT_STYLE_EMPHASIS)) seen|=2;
        if(r->style.flags&AMDT_STYLE_STRIKE) seen|=4;
        if(r->link!=AMDT_NONE) { CHECK(amdt_get_node(d,r->link)->kind==AMDT_LINK); seen|=8; }
        if(r->image!=AMDT_NONE) { CHECK(amdt_get_node(d,r->image)->kind==AMDT_IMAGE); seen|=16; }
        if(r->style.flags&AMDT_STYLE_LITERAL_HTML) seen|=32;
    }
    CHECK(seen==63);
    roundtrip(p); amdt_display_free(p); amdt_free(d);
}

static void scopes_and_scalar_bounds(void)
{
    amdt_document *d=parse("á\n\n| H | *I* |\n| --- | --- |\n| [x](#) | |\n\n~~~\ncode\n~~~");
    amdt_display *p=build(d,1),*q=NULL,*bad=(amdt_display *)1;
    amdt_caret caret={77,77};
    uint32_t i,offset=123,cells=0,empty=0,other=0;
    CHECK(amdt_display_to_semantic(p,1,AMDT_DISPLAY_AFTER,&caret)==AMDT_INVALID_ARGUMENT && caret.node==77);
    CHECK(amdt_display_from_semantic(p,(amdt_caret){2,1},AMDT_DISPLAY_AFTER,&offset)==AMDT_INVALID_ARGUMENT && offset==123);
    CHECK(amdt_display_to_semantic(p,0,(amdt_display_affinity)99,&caret)==AMDT_INVALID_ARGUMENT);
    for(i=0;i<amdt_node_count(d);++i) {
        const amdt_node *n=amdt_get_node(d,i);
        if(n->kind==AMDT_TABLE_CELL || n->kind==AMDT_TABLE_HEADER) {
            q=build(d,i); ++cells;
            if(!amdt_display_text(q).length) ++empty;
            if(n->kind==AMDT_TABLE_HEADER) CHECK(amdt_display_get_run(q,0)->style.flags&AMDT_STYLE_STRONG);
            if(amdt_display_text(q).length && !other) other=amdt_display_get_run(q,0)->start.node;
            roundtrip(q); amdt_display_free(q);
        } else if(n->kind==AMDT_CODE_BLOCK) {
            CHECK(amdt_display_build(d,i,NULL,&bad)==AMDT_INVALID_ARGUMENT && !bad);
        }
    }
    CHECK(cells==4 && empty==1 && other);
    CHECK(amdt_display_from_semantic(p,(amdt_caret){other,0},AMDT_DISPLAY_BEFORE,&offset)==AMDT_INVALID_ARGUMENT);
    CHECK(amdt_display_build(d,0,NULL,&bad)==AMDT_INVALID_ARGUMENT && !bad);
    CHECK(amdt_display_build(NULL,1,NULL,&bad)==AMDT_INVALID_ARGUMENT && !bad);
    roundtrip(p); amdt_display_free(p); amdt_free(d);
}
typedef struct { size_t calls,fail,live; } tracker;
static void *allocate(void *ctx,size_t n)
{
    tracker *t=ctx; void *p;
    if(++t->calls==t->fail) return NULL;
    p=malloc(n); if(p) ++t->live; return p;
}
static void *resize(void *ctx,void *p,size_t n)
{
    tracker *t=ctx; if(++t->calls==t->fail) return NULL; return realloc(p,n);
}
static void release(void *ctx,void *p)
{
    tracker *t=ctx; CHECK(t->live); --t->live; free(p);
}
static int cancel(void *ctx) { unsigned *n=ctx; return !--*n; }
static void limits_and_failures(void)
{
    char input[512]; size_t i,total;
    amdt_document *d;
    amdt_display *p=NULL,*good=NULL;
    amdt_display_options o;
    tracker t={0};
    unsigned remaining;
    for(i=0;i<60;++i) memcpy(input+i*4,"A b ",4);
    input[240]=0;
    d=parse(input); good=build(d,1);
    amdt_display_options_init(&o);
    o.allocator=(amdt_allocator){&t,allocate,resize,release};
    CHECK(amdt_display_build(d,1,&o,&p)==AMDT_OK);
    total=t.calls; CHECK(total>5); amdt_display_free(p); CHECK(!t.live);
    for(i=1;i<=total;++i) {
        t.calls=0; t.fail=i;
        CHECK(amdt_display_build(d,1,&o,&p)==AMDT_OUT_OF_MEMORY && !p && !t.live);
        CHECK(amdt_display_text(good).length==239);
    }
    t.fail=0; t.calls=0;
    o.cancel=cancel; o.cancel_context=&remaining;
    remaining=1;
    CHECK(amdt_display_build(d,1,&o,&p)==AMDT_CANCELLED && !p && !t.live);
    {
        /* Not asked for every character, and stopping works at every question. */
        enum { WORDS=4000 };
        char *text=malloc(WORDS*4+1);
        amdt_document *big;
        unsigned asked,k;
        CHECK(text); for(k=0;k<WORDS;k++) memcpy(text+k*4,"abc ",4);
        text[WORDS*4]=0; big=parse(text); free(text);
        remaining=UINT32_MAX; CHECK(amdt_display_build(big,1,&o,&p)==AMDT_OK);
        asked=UINT32_MAX-remaining; amdt_display_free(p); p=NULL;
        CHECK(asked>=WORDS*4/1024 && asked<=WORDS*4/64);
        for(k=1;k<=asked;k++) {
            remaining=k; CHECK(amdt_display_build(big,1,&o,&p)==AMDT_CANCELLED && !p && !t.live);
        }
        amdt_free(big);
    }
    o.cancel=NULL; o.max_bytes=20;
    CHECK(amdt_display_build(d,1,&o,&p)==AMDT_LIMIT && !p && !t.live);
    o.max_bytes=AMDT_SPAN_LIMIT; o.max_runs=6;
    CHECK(amdt_display_build(d,1,&o,&p)==AMDT_LIMIT && !p && !t.live);
    o.max_runs=AMDT_UNLIMITED; o.max_input_bytes=10;
    CHECK(amdt_display_build(d,1,&o,&p)==AMDT_LIMIT && !p && !t.live);
    o.max_input_bytes=AMDT_UNLIMITED; o.max_bytes=AMDT_SPAN_LIMIT+1;
    CHECK(amdt_display_build(d,1,&o,&p)==AMDT_INVALID_ARGUMENT && !p);
    amdt_display_free(good); amdt_free(d);
    d=parse("a **b** c");
    amdt_display_options_init(&o); o.max_nodes=1;
    CHECK(amdt_display_build(d,1,&o,&p)==AMDT_LIMIT && !p); amdt_free(d);
    printf("  %zu allocation/resize failure points, cancellation and limits preserved no partial projection\n",total);
}
/* Sizes above the former 64 KB and 16384-run ceilings, and exact budgets. */
static void max_display_bytes(void)
{
    const uint32_t bytes=300000u,runs=50000u;
    char *s=malloc(bytes+2u);
    amdt_document *d;
    amdt_display *p=NULL;
    amdt_display_options o;
    CHECK(s); memset(s,'a',bytes+1u); s[bytes+1u]=0;
    d=parse_n(s,bytes,1); p=build(d,1);
    CHECK(amdt_display_text(p).length==bytes && amdt_display_run_count(p)==1);
    amdt_display_free(p);
    amdt_display_options_init(&o); o.max_bytes=bytes;
    CHECK(amdt_display_build(d,1,&o,&p)==AMDT_OK); amdt_display_free(p); amdt_free(d);
    d=parse(s); CHECK(amdt_display_build(d,1,&o,&p)==AMDT_LIMIT && !p);
    amdt_free(d); free(s);
    s=malloc(runs+12u); CHECK(s);
    for(size_t i=0;i<runs-1u;++i) s[i]=i%2?' ':'a';
    memcpy(s+runs-1u,"*b*",4);
    amdt_display_options_init(&o); o.max_runs=runs;
    d=parse(s); CHECK(amdt_display_build(d,1,&o,&p)==AMDT_OK && amdt_display_run_count(p)==runs);
    amdt_display_free(p); amdt_free(d);
    memcpy(s+runs-1u,"*b*[c](#)",10);
    d=parse(s); CHECK(amdt_display_build(d,1,&o,&p)==AMDT_LIMIT && !p);
    amdt_free(d); free(s);
}

/* Differential against the actual existing layout at sufficiently wide
 * width: every emitted fragment must have the exact projected bytes,
 * node/offset, style, link and image. Structural hard breaks are checked
 * independently (they are not glyph fragments). This oracle is NOT
 * independent Unicode conformance; it verifies compatibility of projections. */
static int measure(void *ctx,const char *s,size_t n,amdt_style style,amdt_metrics *out)
{
    unsigned char c=(unsigned char)*s;
    (void)ctx; (void)style;
    out->bytes=c<0x80?1:c<0xe0?2:c<0xf0?3:4;
    out->advance=1; out->ascent=1; out->descent=1; return out->bytes<=n;
}
static uint32_t owner(const amdt_document *d,uint32_t id)
{
    const amdt_node *n;
    while((n=amdt_get_node(d,id))!=NULL) {
        if(n->kind==AMDT_CODE_BLOCK || n->kind==AMDT_HTML_BLOCK) return AMDT_NONE;
        if(scope(n->kind) || n->kind==AMDT_LIST_ITEM) return id;
        id=n->parent;
    }
    return AMDT_NONE;
}
static uint32_t compare_projection(const amdt_document *d,const amdt_layout *layout,amdt_display *p)
{
    uint32_t b=amdt_display_block(p),i,matched=0;
    amdt_view v=amdt_display_text(p);
    uint32_t ri=0,off=0,hard=0,lines=0;
    for(i=0;i<amdt_layout_line_count(layout);++i) {
        const amdt_line *line=amdt_layout_line(layout,i);
        uint32_t j;
        if(line->block==b) ++lines;
        for(j=0;j<line->fragment_count;++j) {
            const amdt_fragment *f=amdt_layout_fragment(layout,line->first_fragment+j);
            const amdt_display_run *r;
            const char *s;
            uint32_t n;
            amdt_view leaf;
            if(owner(d,f->node)!=b) continue;
            if(amdt_display_group(p)!=AMDT_NONE) {
                uint32_t mapped;
                if(amdt_display_from_semantic(p,(amdt_caret){f->node,f->offset},
                   AMDT_DISPLAY_BEFORE,&mapped)!=AMDT_OK) continue;
            }
            r=amdt_display_get_run(p,ri);
            while(r && (r->flags&AMDT_DISPLAY_HARD)) {
                ++hard; ++off; r=amdt_display_get_run(p,++ri);
            }
            CHECK(r && off>=r->offset && off<r->offset+r->length);
            if(amdt_display_group(p)==AMDT_NONE && line->block==b) CHECK(lines==hard+1);
            CHECK(r->style.flags==f->style.flags && r->style.heading_level==f->style.heading_level &&
                  r->link==f->link && r->image==f->image);
            if(f->flags&AMDT_FRAGMENT_SPACE) {
                CHECK(r->flags==AMDT_DISPLAY_SPACE && eq(r->start,(amdt_caret){f->node,f->offset}));
                s=" "; n=1;
            } else {
                leaf=amdt_string(d,amdt_get_node(d,f->node)->text);
                CHECK(f->node==r->start.node && f->offset==r->start.offset+off-r->offset);
                s=leaf.data+f->offset; n=f->length;
            }
            CHECK(n<=r->offset+r->length-off && !memcmp(s,v.data+off,n));
            ++matched; off+=n; if(off==r->offset+r->length) ++ri;
        }
    }
    while(ri<amdt_display_run_count(p)) {
        CHECK(amdt_display_get_run(p,ri)->flags&AMDT_DISPLAY_HARD); ++hard; ++off; ++ri;
    }
    CHECK(off==v.length);
    if(amdt_get_node(d,b)->kind==AMDT_PARAGRAPH || amdt_get_node(d,b)->kind==AMDT_HEADING)
        CHECK(lines==hard+1);
    roundtrip(p);
    return matched;
}
static unsigned differential(const amdt_document *d)
{
    amdt_layout_options o;
    amdt_layout *layout=NULL;
    uint32_t b,i;
    uint64_t matched=0,expected=0;
    unsigned scopes=0;
    amdt_layout_options_init(&o); o.width=1u<<20; o.measure=measure;
    CHECK(amdt_layout_build(d,&o,&layout)==AMDT_OK);
    for(b=1;b<amdt_node_count(d);++b) {
        amdt_kind kind=amdt_get_node(d,b)->kind;
        if(scope(kind)) {
            amdt_display *p=build(d,b); matched+=compare_projection(d,layout,p);
            ++scopes; amdt_display_free(p);
        } else if(kind==AMDT_LIST_ITEM) {
            uint32_t g;
            for(g=amdt_display_next_group(d,b,AMDT_NONE);g!=AMDT_NONE;g=amdt_display_next_group(d,b,g)) {
                amdt_display *p=NULL;
                CHECK(amdt_display_build_group(d,b,g,NULL,&p)==AMDT_OK);
                CHECK(amdt_display_group(p)==g);
                matched+=compare_projection(d,layout,p); ++scopes; amdt_display_free(p);
            }
        }
    }
    for(i=0;i<amdt_layout_fragment_count(layout);++i)
        if(owner(d,amdt_layout_fragment(layout,i)->node)!=AMDT_NONE) ++expected;
    CHECK(matched==expected);
    amdt_layout_free(layout); return scopes;
}
static void tight_list_groups(void)
{
    amdt_document *d=parse("- first **one**\n  ~~~\n  code\n  ~~~\n  after **two**\n  - child");
    amdt_display *a=NULL,*b=NULL,*bad=NULL;
    uint32_t g1=amdt_display_next_group(d,2,AMDT_NONE),g2=amdt_display_next_group(d,2,g1),offset=0;
    CHECK(g1==3 && g2==8 && amdt_display_next_group(d,2,g2)==AMDT_NONE);
    CHECK(amdt_display_next_group(d,2,4)==AMDT_NONE);
    CHECK(amdt_display_build_group(d,2,4,NULL,&bad)==AMDT_INVALID_ARGUMENT && !bad);
    CHECK(amdt_display_build_group(d,2,6,NULL,&bad)==AMDT_INVALID_ARGUMENT && !bad);
    CHECK(amdt_display_build_group(d,2,g1,NULL,&a)==AMDT_OK);
    CHECK(amdt_display_build_group(d,2,g2,NULL,&b)==AMDT_OK);
    expect(a,"first one"); expect(b,"after two");
    CHECK(amdt_display_from_semantic(a,(amdt_caret){10,0},AMDT_DISPLAY_AFTER,&offset)==AMDT_INVALID_ARGUMENT);
    CHECK(amdt_display_from_semantic(b,(amdt_caret){5,0},AMDT_DISPLAY_AFTER,&offset)==AMDT_INVALID_ARGUMENT);
    CHECK(amdt_display_from_semantic(b,(amdt_caret){13,0},AMDT_DISPLAY_AFTER,&offset)==AMDT_INVALID_ARGUMENT);
    CHECK(differential(d)==3); roundtrip(a); roundtrip(b);
    amdt_display_free(b); amdt_display_free(a); amdt_free(d);
}
static void differential_fixture(void)
{
    amdt_document *d=parse("# título **x *y***\n\n> [ ](#)A[  ](#)\n> [ B](#)  \n> C  \n> D `a  b\tc` ![alt](x) &amp; <b>raw</b>\n\n- lista ~~riscada~~\n\n| A | B |\n| --- | --- |\n| [link](#) | |\n\n~~~\ncode\n~~~");
    unsigned n=differential(d);
    CHECK(n==7); printf("  %u paragraph/heading/cell projections match layout fragments\n",n); amdt_free(d);
}

int main(int argc,char **argv)
{
    unsigned groups=0;
    if(argc==2 && (!strcmp(argv[1],"--commonmark") || !strcmp(argv[1],"--gfm"))) {
        char *buf=malloc((8u*1024u*1024u));
        size_t n;
        amdt_document *d;
        CHECK(buf);
        n=fread(buf,1,(8u*1024u*1024u),stdin);
        CHECK(n<(8u*1024u*1024u) && !ferror(stdin));
        d=parse_n(buf,n,!strcmp(argv[1],"--gfm")); printf("%u\n",differential(d));
        amdt_free(d); free(buf); return 0;
    }
    RUN(collapsed_multileaf); RUN(trim_and_hard_break); RUN(style_literal_and_entities);
    RUN(scopes_and_scalar_bounds); RUN(limits_and_failures); RUN(max_display_bytes); RUN(tight_list_groups); RUN(differential_fixture);
    printf("%u display projection groups passed\n",groups); return 0;
}
