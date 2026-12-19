#include "amdt_action.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)
#define RUN(f) do { f(); puts("PASS " #f); ++count; } while (0)

/* Synthetic font metrics, NOT Unicode shaping. A combining acute after a
 * scalar is grouped here only to prove that the engine honors provider units. */
static size_t scalar(const char *s)
{
    unsigned c = (unsigned char)*s;
    return c < 0x80 ? 1 : c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4;
}
static int metrics(void *ctx, const char *s, size_t n, amdt_style style, amdt_metrics *m)
{
    (void)ctx;
    m->bytes = scalar(s);
    if (m->bytes+2 <= n && (unsigned char)s[m->bytes] == 0xcc &&
        (unsigned char)s[m->bytes+1] == 0x81) m->bytes += 2;
    m->advance = *s == 'W' ? 6 : *s == ' ' ? 2 : *s == '\t' ? 8 : 3;
    if (style.flags & AMDT_STYLE_STRONG) ++m->advance;
    m->ascent = 5 + style.heading_level * 2;
    m->descent = 2;
    return 1;
}

static amdt_document *parse(const char *s)
{
    amdt_document *d = NULL;
    amdt_options o;
    amdt_options_init(&o); o.gfm = 1;
    CHECK(amdt_parse(s, strlen(s), &o, &d) == AMDT_OK);
    return d;
}
static amdt_layout_options options(uint32_t width)
{
    amdt_layout_options o;
    amdt_layout_options_init(&o);
    o.width = width; o.indent = 5; o.block_gap = 3;
    o.min_ascent = 5; o.min_descent = 2; o.measure = metrics;
    return o;
}
static void invariants(const amdt_document *d, const amdt_layout *l, const amdt_layout_options *o)
{
    uint32_t i,j,k = 0,bottom = 0,rightmost = 0;
    for (i=0; i<amdt_layout_line_count(l); ++i) {
        const amdt_line *line = amdt_layout_line(l,i);
        uint32_t x = line->x;
        CHECK(line->first_fragment == k && line->y >= bottom);
        if(line->flags&AMDT_LINE_CODE_HEADER) {
            CHECK(amdt_get_node(d,line->block)->kind==AMDT_CODE_BLOCK &&
                  !line->fragment_count && line->ascent==o->code_header_height &&
                  !line->descent && line->action_width==o->code_action_width &&
                  line->width>=line->action_width);
            CHECK(amdt_layout_hit(l,line->x,line->y)==AMDT_NONE);
            CHECK(amdt_action_at(l,line->x+line->width-1,line->y).kind==AMDT_ACTION_COPY_CODE);
            CHECK(amdt_action_at(l,line->x+line->width,line->y).kind==AMDT_ACTION_NONE);
            x=line->x+line->width;
            CHECK(!!(line->flags&AMDT_LINE_OVERFLOW)==(x>o->width));
            if(x>rightmost) rightmost=x;
            bottom=line->y+line->ascent;
            continue;
        }
        CHECK(line->ascent >= o->min_ascent && line->descent >= o->min_descent && !line->action_width);
        CHECK(amdt_get_node(d,line->block));
        CHECK(line->x < o->width);
        if (line->item != AMDT_NONE) CHECK(amdt_get_node(d,line->item)->kind == AMDT_LIST_ITEM);
        for (j=0; j<line->fragment_count; ++j,++k) {
            const amdt_fragment *f=amdt_layout_fragment(l,k);
            const amdt_node *n=amdt_get_node(d,f->node);
            amdt_view v;
            CHECK(n && ((line->flags&AMDT_LINE_TABLE)?f->x>=x:f->x==x) && f->ascent <= line->ascent && f->descent <= line->descent);
            v=amdt_string(d,n->text);
            CHECK(f->offset <= v.length && f->length <= v.length-f->offset);
            if (f->offset < v.length) CHECK(((unsigned char)v.data[f->offset]&0xc0)!=0x80);
            if (f->offset+f->length < v.length) CHECK(((unsigned char)v.data[f->offset+f->length]&0xc0)!=0x80);
            if (f->advance) CHECK(amdt_layout_hit(l,f->x,line->y)==k);
            if (f->link != AMDT_NONE) CHECK(amdt_get_node(d,f->link)->kind==AMDT_LINK);
            if (f->image != AMDT_NONE) CHECK(amdt_get_node(d,f->image)->kind==AMDT_IMAGE);
            if (line->flags&AMDT_LINE_TABLE) {
                const amdt_cell_box *box=amdt_layout_cell(l,f->cell);
                CHECK(box && f->x>=box->x && f->x+f->advance<=box->x+box->width &&
                      line->y>=box->y && line->y+line->ascent+line->descent<=box->y+box->height);
            } else CHECK(f->cell==AMDT_NONE);
            x=f->x+f->advance;
        }
        if (line->flags&AMDT_LINE_TABLE) { CHECK(x-line->x<=line->width); x=line->x+line->width; }
        else CHECK(x-line->x == line->width);
        CHECK(!!(line->flags & AMDT_LINE_OVERFLOW) == (x>o->width));
        if (x>rightmost) rightmost=x;
        bottom=line->y+line->ascent+line->descent;
        CHECK(amdt_layout_hit(l,x,line->y)==AMDT_NONE);
    }
    CHECK(k==amdt_layout_fragment_count(l));
    for(i=0;i<amdt_layout_cell_count(l);++i) {
        const amdt_cell_box *box=amdt_layout_cell(l,i);
        CHECK(box->width && box->height && amdt_get_node(d,box->node));
        if (bottom<box->y+box->height) bottom=box->y+box->height;
        if (rightmost<box->x+box->width) rightmost=box->x+box->width;
    }
    CHECK(bottom==amdt_layout_height(l) && rightmost==amdt_layout_width(l));
    CHECK(!amdt_layout_line(l,amdt_layout_line_count(l)) && !amdt_layout_fragment(l,k));
    CHECK(amdt_layout_hit(l,0,bottom)==AMDT_NONE);
}
static amdt_layout *build(amdt_document *d, amdt_layout_options o)
{
    amdt_layout *l=NULL;
    CHECK(amdt_layout_build(d,&o,&l)==AMDT_OK && l);
    invariants(d,l,&o);
    return l;
}
static void expect_line(const amdt_document *d,const amdt_layout *l,uint32_t i,const char *expected)
{
    const amdt_line *line=amdt_layout_line(l,i);
    size_t off=0,n=strlen(expected);
    uint32_t j;
    CHECK(line);
    for(j=0;j<line->fragment_count;++j) {
        const amdt_fragment *f=amdt_layout_fragment(l,line->first_fragment+j);
        const amdt_node *node=amdt_get_node(d,f->node);
        amdt_view v=amdt_string(d,node->text);
        const char *s=f->flags&AMDT_FRAGMENT_SPACE?" ":v.data+f->offset;
        size_t len=f->flags&AMDT_FRAGMENT_SPACE?1:f->length;
        CHECK(len<=n-off && !memcmp(expected+off,s,len));
        off+=len;
    }
    CHECK(off==n);
}

static void words_and_reflow(void)
{
    amdt_document *d=parse("aa   WW ccc");
    amdt_layout *wide=build(d,options(40)), *narrow=build(d,options(13));
    CHECK(amdt_layout_line_count(wide)==1 && amdt_layout_line_count(narrow)==3);
    expect_line(d,wide,0,"aa WW ccc");
    expect_line(d,narrow,0,"aa"); expect_line(d,narrow,1,"WW"); expect_line(d,narrow,2,"ccc");
    CHECK(amdt_layout_line(wide,0)->width==31);
    amdt_layout_free(narrow); expect_line(d,wide,0,"aa WW ccc");
    amdt_layout_free(wide); amdt_free(d);
}
static void styles_and_word_boundaries(void)
{
    amdt_document *d=parse("# Aa\n\nx a**b**c [z](url) ![alt](image) ~~q~~ `code`");
    amdt_layout *l=build(d,options(12)),*wide=build(d,options(200));
    uint32_t i,flags=0;
    expect_line(d,l,0,"Aa"); expect_line(d,l,1,"x"); expect_line(d,l,2,"abc");
    CHECK(amdt_layout_line(l,0)->ascent==7);
    for(i=0;i<amdt_layout_fragment_count(wide);++i) {
        const amdt_fragment *f=amdt_layout_fragment(wide,i);
        flags |= f->style.flags;
        if(f->style.flags&AMDT_STYLE_LINK) CHECK(f->link!=AMDT_NONE);
        if(f->style.flags&AMDT_STYLE_IMAGE_ALT) CHECK(f->image!=AMDT_NONE);
    }
    CHECK((flags&(AMDT_STYLE_STRONG|AMDT_STYLE_LINK|AMDT_STYLE_IMAGE_ALT|
                 AMDT_STYLE_STRIKE|AMDT_STYLE_CODE))==
                (AMDT_STYLE_STRONG|AMDT_STYLE_LINK|AMDT_STYLE_IMAGE_ALT|
                 AMDT_STYLE_STRIKE|AMDT_STYLE_CODE));
    amdt_layout_free(l); amdt_layout_free(wide); amdt_free(d);
}
static void utf8_clusters_and_tiny_window(void)
{
    amdt_document *d=parse("a\xcc\x81" "é😀W");
    amdt_layout *l=build(d,options(1));
    CHECK(amdt_layout_line_count(l)==4);
    expect_line(d,l,0,"a\xcc\x81"); expect_line(d,l,1,"é"); expect_line(d,l,2,"😀"); expect_line(d,l,3,"W");
    CHECK(amdt_layout_fragment(l,0)->length==3);
    CHECK(amdt_layout_width(l)==6 && amdt_layout_line(l,3)->flags&AMDT_LINE_OVERFLOW);
    amdt_layout_free(l); amdt_free(d);
}
static void breaks_and_literals(void)
{
    amdt_document *d=parse("a\nb  \nc\n\n```\n  a\n\n b\n```\n\n<script>x</script>\n");
    amdt_layout *l=build(d,options(200));
    CHECK(amdt_layout_line_count(l)==6);
    expect_line(d,l,0,"a b"); expect_line(d,l,1,"c");
    expect_line(d,l,2,"  a"); expect_line(d,l,3,""); expect_line(d,l,4," b");
    expect_line(d,l,5,"<script>x</script>");
    CHECK(amdt_layout_fragment(l,amdt_layout_line(l,5)->first_fragment)->style.flags&AMDT_STYLE_LITERAL_HTML);
    CHECK(amdt_layout_line(l,1)->y==7 && amdt_layout_line(l,2)->y==17);
    CHECK(amdt_layout_hit(l,1,15)==AMDT_NONE);
    amdt_layout_free(l); amdt_free(d);
}
static void code_tabs_and_horizontal_overflow(void)
{
    amdt_document *d=parse("~~~c\nA\tB\tC\n\nxx\tZ\n~~~\n");
    amdt_layout_options o=options(6);
    amdt_layout *l=build(d,o),*wide=build(d,options(100));
    const amdt_fragment *a=amdt_layout_fragment(l,1),*b=amdt_layout_fragment(l,3);
    CHECK(amdt_layout_line_count(l)==3 && amdt_layout_line_count(wide)==3);
    CHECK(amdt_layout_width(l)==19 && amdt_layout_width(wide)==19);
    CHECK(amdt_layout_line(l,0)->flags&AMDT_LINE_OVERFLOW);
    CHECK(a->flags==AMDT_FRAGMENT_TAB && a->x==3 && a->advance==5 && a->length==1);
    CHECK(b->flags==AMDT_FRAGMENT_TAB && b->x==11 && b->advance==5);
    CHECK(amdt_layout_hit(l,4,0)==1);
    expect_line(d,l,0,"A\tB\tC"); expect_line(d,l,1,""); expect_line(d,l,2,"xx\tZ");
    amdt_layout_free(l); amdt_layout_free(wide);
    o=options(100); o.tab_columns=8;
    l=build(d,o); CHECK(amdt_layout_fragment(l,1)->advance==13 && amdt_layout_width(l)==35);
    amdt_layout_free(l); o.tab_columns=0;
    CHECK(amdt_layout_build(d,&o,&l)==AMDT_INVALID_ARGUMENT && !l);
    o.tab_columns=65; CHECK(amdt_layout_build(d,&o,&l)==AMDT_INVALID_ARGUMENT && !l);
    amdt_free(d);
}
static void inline_code_tabs(void)
{
    amdt_document *d=parse("`a\tb`");
    amdt_layout *l=build(d,options(50));
    const amdt_fragment *t=amdt_layout_fragment(l,1);
    CHECK(t->flags==AMDT_FRAGMENT_TAB && t->advance==8 && t->x==3);
    CHECK(t->style.flags&AMDT_STYLE_CODE);
    expect_line(d,l,0,"a\tb"); amdt_layout_free(l); amdt_free(d);
}
static void list_quote_rule(void)
{
    amdt_document *d=parse("> 3. first item\n>    - [x] nested\n> 4. second\n\n---");
    amdt_layout *l=build(d,options(100));
    const amdt_line *a=amdt_layout_line(l,0),*b=amdt_layout_line(l,1),*c=amdt_layout_line(l,2);
    CHECK(amdt_layout_line_count(l)==4);
    CHECK(a->ordinal==3 && a->x==10 && a->quote_depth==1);
    CHECK(b->ordinal==0 && b->x==15 && amdt_get_node(d,b->item)->task==AMDT_TASK_CHECKED);
    CHECK(c->ordinal==4 && c->x==10);
    CHECK(amdt_get_node(d,amdt_layout_line(l,3)->block)->kind==AMDT_RULE);
    amdt_layout_free(l); amdt_free(d);
}
static void table_columns_align(void)
{
    amdt_document *d=parse("| long | heading | wide |\n| :--- | :---: | ---: |\n| a | b | c |\n");
    amdt_layout *l=build(d,options(200));
    const amdt_cell_box *a=amdt_layout_cell(l,3),*b=amdt_layout_cell(l,4),*c=amdt_layout_cell(l,5);
    const amdt_line *line=amdt_layout_line(l,1);
    const amdt_fragment *fa=amdt_layout_fragment(l,line->first_fragment),
                        *fb=amdt_layout_fragment(l,line->first_fragment+1),
                        *fc=amdt_layout_fragment(l,line->first_fragment+2);
    CHECK(amdt_layout_line_count(l)==2 && amdt_layout_cell_count(l)==6);
    CHECK(amdt_layout_cell(l,0)->flags&AMDT_CELL_HEADER);
    CHECK(!(a->flags&AMDT_CELL_HEADER) && a->y==b->y && b->y==c->y);
    CHECK(a->alignment==AMDT_ALIGN_LEFT && b->alignment==AMDT_ALIGN_CENTER && c->alignment==AMDT_ALIGN_RIGHT);
    CHECK(a->width==amdt_layout_cell(l,0)->width && b->width==amdt_layout_cell(l,1)->width);
    CHECK(a->x+a->width==b->x && b->x+b->width==c->x);
    CHECK(fa->x==a->x+4 && fb->x==b->x+(b->width-fb->advance)/2 &&
          fc->x+fc->advance==c->x+c->width-4);
    CHECK(amdt_layout_hit(l,b->x,line->y)==AMDT_NONE);
    CHECK(amdt_layout_hit(l,fb->x,line->y)==line->first_fragment+1);
    expect_line(d,l,1,"abc");
    amdt_layout_free(l); amdt_free(d);
}
static void table_wrap_overflow_empty(void)
{
    amdt_document *d=parse("before\n\n| a | b |\n| - | - |\n| many words wrap here | WWW |\n| | [link](url) |\n\nafter");
    amdt_layout *wide=build(d,options(200)),*narrow=build(d,options(40)),*tiny=build(d,options(1));
    const amdt_cell_box *a=amdt_layout_cell(narrow,2),*b=amdt_layout_cell(narrow,3);
    uint32_t i,linked=0;
    CHECK(amdt_layout_cell_count(wide)==6 && amdt_layout_cell_count(narrow)==6);
    CHECK(amdt_layout_line_count(narrow)>amdt_layout_line_count(wide));
    CHECK(a->height==b->height && a->height>amdt_layout_cell(wide,2)->height);
    CHECK(amdt_layout_cell(narrow,4)->height==amdt_layout_cell(narrow,5)->height);
    CHECK(amdt_layout_width(tiny)>1 && amdt_layout_cell_count(tiny)==6);
    for(i=0;i<amdt_layout_fragment_count(narrow);++i)
        if(amdt_layout_fragment(narrow,i)->link!=AMDT_NONE) ++linked;
    CHECK(linked>0);
    amdt_layout_free(tiny); amdt_layout_free(narrow); amdt_layout_free(wide); amdt_free(d);
}
static void table_limits(void)
{
    amdt_document *d=parse("| a | b |\n| - | - |\n| c | d |\n");
    amdt_layout *l=NULL;
    amdt_layout_options o=options(100);
    o.max_table_columns=1;
    CHECK(amdt_layout_build(d,&o,&l)==AMDT_LIMIT && !l);
    o=options(100); o.max_table_cells=3;
    CHECK(amdt_layout_build(d,&o,&l)==AMDT_LIMIT && !l);
    o=options(100); o.max_extent=100; o.table_padding=50;
    CHECK(amdt_layout_build(d,&o,&l)==AMDT_LIMIT && !l);
    amdt_free(d);
}
static void empty_document(void)
{
    amdt_document *d=parse("");
    amdt_layout *l=build(d,options(1));
    CHECK(!amdt_layout_line_count(l) && !amdt_layout_fragment_count(l));
    amdt_layout_free(l); amdt_free(d);
}
static int bad_measure(void *ctx,const char *s,size_t n,amdt_style style,amdt_metrics *m)
{
    (void)ctx;(void)s;(void)n;(void)style;
    m->bytes=1; m->advance=1; return 1;
}
static int zero_measure(void *ctx,const char *s,size_t n,amdt_style style,amdt_metrics *m)
{
    (void)ctx;
    metrics(NULL,s,n,style,m);
    if(*s=='z') m->advance=0;
    return 1;
}
static void invalid_provider_and_zero_width(void)
{
    amdt_document *d=parse("é"), *z=parse("zzaz");
    amdt_layout_options o=options(20);
    amdt_layout *l=NULL;
    o.measure=bad_measure;
    CHECK(amdt_layout_build(d,&o,&l)==AMDT_INVALID_ARGUMENT && !l);
    o.measure=zero_measure; l=build(z,o);
    CHECK(amdt_layout_hit(l,0,0)==2 && amdt_layout_hit(l,3,0)==AMDT_NONE);
    amdt_layout_free(l); amdt_free(z); amdt_free(d);
}
static int cancel(void *p) { unsigned *n=p; return !--*n; }
static void limits_cancel_and_existing_layout(void)
{
    amdt_document *d=parse("abc def ghi jkl");
    amdt_layout *original=build(d,options(100)),*failed=NULL;
    amdt_layout_options o=options(3);
    unsigned n=5;
    o.max_lines=1;
    CHECK(amdt_layout_build(d,&o,&failed)==AMDT_LIMIT && !failed);
    o=options(100); o.max_fragments=2;
    CHECK(amdt_layout_build(d,&o,&failed)==AMDT_LIMIT && !failed);
    o=options(3); o.max_extent=10;
    CHECK(amdt_layout_build(d,&o,&failed)==AMDT_LIMIT && !failed);
    n=1; o=options(100); o.cancel=cancel; o.cancel_context=&n;
    CHECK(amdt_layout_build(d,&o,&failed)==AMDT_CANCELLED && !failed);
    {
        /* Asked often enough to stop soon, but not for every unit: the answer
         * can cost more than the unit. Stopping works at every question. */
        enum { WORDS=4000 };
        char *text=malloc(WORDS*4+1);
        amdt_document *big;
        unsigned asked,k;
        CHECK(text); for(k=0;k<WORDS;k++) memcpy(text+k*4,"abc ",4);
        text[WORDS*4]=0; big=parse(text); free(text);
        n=UINT32_MAX; CHECK(amdt_layout_build(big,&o,&failed)==AMDT_OK);
        asked=UINT32_MAX-n; amdt_layout_free(failed); failed=NULL;
        CHECK(asked>=WORDS*4/1024 && asked<=WORDS*4/64);
        for(k=1;k<=asked;k++) { n=k; CHECK(amdt_layout_build(big,&o,&failed)==AMDT_CANCELLED && !failed); }
        amdt_free(big);
    }
    expect_line(d,original,0,"abc def ghi jkl");
    amdt_layout_free(original); amdt_free(d);
}

typedef struct { size_t calls, fail_at, live; } alloc_state;
static void *alloc(void *ctx,size_t n)
{
    alloc_state *a=ctx; void *p;
    if(++a->calls==a->fail_at) return NULL;
    p=malloc(n); if(p) ++a->live; return p;
}
static void *resize(void *ctx,void *p,size_t n)
{
    alloc_state *a=ctx;
    if(++a->calls==a->fail_at) return NULL;
    return realloc(p,n);
}
static void release(void *ctx,void *p)
{
    alloc_state *a=ctx;
    CHECK(a->live); --a->live; free(p);
}
static void allocation_failures(void)
{
    amdt_document *d=parse("abcdefghijklmnopqrstuv abcdefghijklmnopqrstuv abcdefghijklmnopqrstuv");
    amdt_layout_options o=options(3);
    alloc_state a={0,0,0};
    size_t total,i;
    amdt_layout *l;
    o.allocator.context=&a; o.allocator.allocate=alloc; o.allocator.resize=resize; o.allocator.release=release;
    l=build(d,o); total=a.calls; amdt_layout_free(l);
    CHECK(a.live==0 && total>4);
    for(i=1;i<=total;++i) {
        a.calls=0; a.fail_at=i;
        CHECK(amdt_layout_build(d,&o,&l)==AMDT_OUT_OF_MEMORY && !l && !a.live);
    }
    printf("  %zu allocation failure points\n",total);
    amdt_free(d);
}

/* Artificial provider: break after |, and count calls per ordinary span.
 * Whole-chunk measurement proves that legal positions affect wrap without
 * relying on emergency scalar splitting. */
typedef struct { unsigned calls,mode; } break_probe;
static amdt_status fake_breaks(void *ctx,const char *s,size_t n,amdt_style style,unsigned char *out)
{
    break_probe *b=ctx;
    size_t i;
    (void)style;
    ++b->calls;
    memset(out,0,n);
    if(b->mode==1) { out[0]=1; return AMDT_OK; } /* split scalar */
    if(b->mode==2) { out[n-1]=1; return AMDT_OK; }
    if(b->mode==3) return AMDT_CANCELLED;
    if(b->mode==4) { out[0]=2; return AMDT_OK; }
    for(i=0;i+1<n;++i) if(s[i]=='|') out[i]=1;
    return AMDT_OK;
}
static int whole_metrics(void *ctx,const char *s,size_t n,amdt_style style,amdt_metrics *m)
{
    (void)ctx; (void)s; (void)style;
    m->bytes=n; m->advance=(uint32_t)n*3u; m->ascent=5; m->descent=2;
    return 1;
}
static void soft_break_provider(void)
{
    amdt_document *d=parse("ab cd|ef|gh\n\n`x|y|z`\n\n~~~\nz|a|b\n~~~"),
                  *invalid=parse("éz"),*table=parse("| head |\n| --- |\n| ab|\n");
    amdt_layout_options o=options(18);
    amdt_layout *l,*old,*bad=NULL;
    break_probe p={0,0};
    alloc_state a={0,0,0};
    unsigned i;
    size_t total;
    o.measure=whole_metrics;
    old=build(d,o);
    CHECK(amdt_layout_width(old)>o.width); /* indivisible 8-byte word */
    o.breaks=fake_breaks; o.break_context=&p;
    l=build(d,o);
    CHECK(p.calls==2); /* no callbacks on inline/fenced code */
    expect_line(d,l,0,"ab cd|");
    expect_line(d,l,1,"ef|gh");
    expect_line(d,l,2,"x|y|z");
    expect_line(d,l,3,"z|a|b");
    CHECK(amdt_layout_width(l)<=o.width);
    amdt_layout_free(l);
    for(i=1;i<=4;++i) {
        p.mode=i;
        CHECK(amdt_layout_build(invalid,&o,&bad)==(i==3?AMDT_CANCELLED:AMDT_INVALID_ARGUMENT) && !bad);
    }
    p.mode=0;
    o.allocator.context=&a; o.allocator.allocate=alloc; o.allocator.resize=resize; o.allocator.release=release;
    l=build(d,o); total=a.calls; amdt_layout_free(l);
    CHECK(!a.live && total>0);
    for(i=1;i<=total;++i) {
        a.calls=0; a.fail_at=i;
        CHECK(amdt_layout_build(d,&o,&bad)==AMDT_OUT_OF_MEMORY && !bad && !a.live);
    }
    a.fail_at=0; a.calls=0;
    l=build(table,o); total=a.calls; amdt_layout_free(l);
    CHECK(!a.live && total>0);
    for(i=1;i<=total;++i) {
        a.calls=0; a.fail_at=i;
        CHECK(amdt_layout_build(table,&o,&bad)==AMDT_OUT_OF_MEMORY && !bad && !a.live);
    }
    CHECK(amdt_layout_width(old)>o.width);
    amdt_layout_free(old); amdt_free(d); amdt_free(invalid); amdt_free(table);
}

static void table_allocation_and_cancel(void)
{
    amdt_document *d=parse("> | header | right |\n> | --- | ---: |\n> | several words | [link](url) |\n\n| a | b |\n| - | - |\n| x | y |");
    amdt_layout_options o=options(40);
    alloc_state a={0,0,0};
    size_t total,i;
    unsigned countdown;
    amdt_layout *l=NULL;
    o.allocator.context=&a; o.allocator.allocate=alloc; o.allocator.resize=resize; o.allocator.release=release;
    l=build(d,o); total=a.calls;
    CHECK(amdt_layout_cell_count(l)==8);
    CHECK(amdt_layout_cell(l,0)->x==o.indent && amdt_layout_line(l,0)->quote_depth==1);
    amdt_layout_free(l);
    CHECK(!a.live && total>30);
    for(i=1;i<=total;++i) {
        a.calls=0; a.fail_at=i;
        CHECK(amdt_layout_build(d,&o,&l)==AMDT_OUT_OF_MEMORY && !l && !a.live);
    }
    a.calls=0; a.fail_at=0; o.cancel=cancel; o.cancel_context=&countdown;
    {
        /* Stopping works at every question, also inside the table. */
        static const char row[]="| several words here | x |\n";
        enum { ROWS=1000 };
        static const char head[]="| header | right |\n| --- | ---: |\n";
        char *text=malloc(sizeof(head)+ROWS*sizeof(row));
        amdt_document *big;
        unsigned asked,k;
        CHECK(text); memcpy(text,head,sizeof(head));
        for(k=0;k<ROWS;k++) memcpy(text+sizeof(head)-1+k*(sizeof(row)-1),row,sizeof(row));
        big=parse(text); free(text);
        countdown=UINT32_MAX; CHECK(amdt_layout_build(big,&o,&l)==AMDT_OK);
        asked=UINT32_MAX-countdown; amdt_layout_free(l); l=NULL;
        CHECK(asked>ROWS/200 && asked<ROWS);
        for(k=1;k<=asked;k++) {
            countdown=k; CHECK(amdt_layout_build(big,&o,&l)==AMDT_CANCELLED && !l && !a.live);
        }
        amdt_free(big);
    }
    o.cancel=NULL; o.max_table_cells=7;
    CHECK(amdt_layout_build(d,&o,&l)==AMDT_LIMIT && !l && !a.live);
    printf("  %zu table allocation failure points, cancel and aggregate cap\n",total);
    amdt_free(d);
}

static void table_stress(void)
{
    char input[4096];
    unsigned i,j,k;
    for(i=0;i<100;++i) {
        unsigned columns=1+i%8,rows=1+i%5;
        size_t n=0;
        amdt_document *d;
        amdt_layout *a,*b;
        amdt_layout_options o=options(1+i%97);
        for(j=0;j<columns;++j) n+=(size_t)snprintf(input+n,sizeof(input)-n,"| H%u ",j);
        n+=(size_t)snprintf(input+n,sizeof(input)-n,"|\n");
        for(j=0;j<columns;++j) n+=(size_t)snprintf(input+n,sizeof(input)-n,"| %s ",j%3==0?":---":j%3==1?":---:":"---:");
        n+=(size_t)snprintf(input+n,sizeof(input)-n,"|\n");
        for(k=0;k<rows;++k) {
            for(j=0;j<columns;++j) n+=(size_t)snprintf(input+n,sizeof(input)-n,"| %s ",(i+j+k)%4==0?"":(i+j+k)%4==1?"a b c":(i+j+k)%4==2?"WWWW":"é");
            n+=(size_t)snprintf(input+n,sizeof(input)-n,"|\n");
        }
        CHECK(n<sizeof(input));
        d=parse(input); a=build(d,o); b=build(d,o);
        CHECK(amdt_layout_cell_count(a)==columns*(rows+1) && amdt_layout_cell_count(a)==amdt_layout_cell_count(b));
        CHECK(amdt_layout_height(a)==amdt_layout_height(b) && amdt_layout_width(a)==amdt_layout_width(b));
        for(j=0;j<amdt_layout_cell_count(a);++j) {
            const amdt_cell_box *x=amdt_layout_cell(a,j),*y=amdt_layout_cell(b,j);
            CHECK(x->x==y->x && x->y==y->y && x->width==y->width && x->height==y->height);
        }
        amdt_layout_free(a); amdt_layout_free(b); amdt_free(d);
    }
}

static void stress_reflow(void)
{
    static const char alphabet[]="abc W*~[]()#\n\t!>-_`";
    uint32_t seed=42;
    char s[129];
    unsigned i,j;
    for(i=0;i<300;++i) {
        unsigned len=i%sizeof(s);
        amdt_document *d; amdt_layout *a,*b;
        amdt_layout_options o=options(1+i%90);
        for(j=0;j<len;++j) {
            seed=seed*1664525u+1013904223u;
            s[j]=alphabet[(seed>>8)%(sizeof(alphabet)-1)];
        }
        s[len]=0; d=parse(s); a=build(d,o); b=build(d,o);
        CHECK(amdt_layout_line_count(a)==amdt_layout_line_count(b));
        CHECK(amdt_layout_fragment_count(a)==amdt_layout_fragment_count(b));
        CHECK(amdt_layout_height(a)==amdt_layout_height(b));
        for(j=0;j<amdt_layout_line_count(a);++j) {
            const amdt_line *x=amdt_layout_line(a,j),*y=amdt_layout_line(b,j);
            CHECK(x->width==y->width && x->y==y->y && x->fragment_count==y->fragment_count &&
                  x->block==y->block && x->item==y->item && x->ordinal==y->ordinal);
        }
        amdt_layout_free(a); amdt_layout_free(b); amdt_free(d);
    }
}
static void long_word_and_deep_nesting(void)
{
    char *s=malloc(20001);
    amdt_document *d;
    amdt_layout *l;
    amdt_options p;
    amdt_layout_options o=options(7);
    size_t j;
    CHECK(s);
    memset(s,'a',20000); s[20000]=0;
    d=parse(s); l=build(d,o);
    CHECK(amdt_layout_fragment_count(l)==20000 && amdt_layout_line_count(l)==10000);
    amdt_layout_free(l); amdt_free(d);
    for(j=0;j<150;++j) { s[j*2]='>'; s[j*2+1]=' '; }
    s[300]='a'; s[301]=0;
    amdt_options_init(&p); p.max_depth=300; d=NULL;
    CHECK(amdt_parse(s,301,&p,&d)==AMDT_OK);
    CHECK(amdt_layout_build(d,&o,&l)==AMDT_LIMIT && l==NULL);
    amdt_free(d); free(s);
}
/* The children of the document, each from the height where the one before it
 * ended, are the document. Joined units cover the same text and width. */
static void subtrees_and_joined_units(void)
{
    static const char text[]="# Head *one*\n\npara **bold** and WWWWWWWWWWWWWWWWWWWWWWWW e\xcc\x81\xc3\xa9\n\n"
        "- a\n- b\n\n  c\n\n    - deep `co  de`\n\n> quote\n> more\n\n```c\nint\tx;\n\ny\n```\n\n"
        "| h | WWWW |\n|:-:|--:|\n| a b c d e f | g |\n\n<div>\nraw\n\n---\n\n1. x\n2. [l](u)  \n   y\n";
    amdt_document *d=parse(text);
    uint32_t width;
    for(width=1;width<90;width+=4) {
        amdt_layout_options o=options(width);
        amdt_layout *all=NULL,*joined=NULL;
        uint32_t id,line=0,fragment=0,cell=0,y=0,any=0,i,j,k=0;
        CHECK(amdt_layout_build(d,&o,&all)==AMDT_OK);
        for(id=amdt_get_node(d,0)->first_child;id!=AMDT_NONE;id=amdt_get_node(d,id)->next_sibling) {
            amdt_layout *part=NULL;
            o.origin_y=any?y+o.block_gap:0;
            CHECK(amdt_layout_build_subtree(d,id,&o,&part)==AMDT_OK);
            for(i=0;i<amdt_layout_line_count(part);i++,line++) {
                amdt_line a=*amdt_layout_line(part,i);
                a.first_fragment+=fragment;
                CHECK(line<amdt_layout_line_count(all) && !memcmp(&a,amdt_layout_line(all,line),sizeof(a)));
            }
            for(i=0;i<amdt_layout_fragment_count(part);i++) {
                amdt_fragment f=*amdt_layout_fragment(part,i);
                if(f.cell!=AMDT_NONE) f.cell+=cell;
                CHECK(!memcmp(&f,amdt_layout_fragment(all,fragment+i),sizeof(f)));
            }
            for(i=0;i<amdt_layout_cell_count(part);i++)
                CHECK(!memcmp(amdt_layout_cell(part,i),amdt_layout_cell(all,cell+i),sizeof(amdt_cell_box)));
            fragment+=amdt_layout_fragment_count(part); cell+=amdt_layout_cell_count(part);
            if(amdt_layout_line_count(part)) { y=amdt_layout_height(part); any=1; }
            amdt_layout_free(part);
        }
        CHECK(line==amdt_layout_line_count(all) && fragment==amdt_layout_fragment_count(all) &&
              cell==amdt_layout_cell_count(all) && y==amdt_layout_height(all));
        o.origin_y=0; o.merge=1;
        CHECK(amdt_layout_build(d,&o,&joined)==AMDT_OK);
        CHECK(amdt_layout_line_count(joined)==line && amdt_layout_height(joined)==y &&
              amdt_layout_width(joined)==amdt_layout_width(all) && amdt_layout_fragment_count(joined)<=fragment);
        for(i=0;i<line;i++) {
            const amdt_line *a=amdt_layout_line(all,i),*b=amdt_layout_line(joined,i);
            CHECK(a->y==b->y && a->width==b->width && a->block==b->block && a->flags==b->flags);
            for(j=0;j<b->fragment_count;j++) {
                const amdt_fragment *f=amdt_layout_fragment(joined,b->first_fragment+j);
                uint32_t length=0,advance=0;
                do {
                    const amdt_fragment *g=amdt_layout_fragment(all,k++);
                    CHECK(g && g->node==f->node && g->offset==f->offset+length && g->x==f->x+advance &&
                          g->cell==f->cell && g->flags==f->flags && !memcmp(&g->style,&f->style,sizeof(f->style)));
                    length+=g->length; advance+=g->advance;
                } while(length<f->length);
                CHECK(length==f->length && advance==f->advance);
            }
        }
        CHECK(k==fragment);
        amdt_layout_free(all); amdt_layout_free(joined);
    }
    amdt_free(d);
}

static void code_header_geometry(void)
{
    amdt_document *d=parse("~~~c\na\n~~~\n\n```\n```");
    amdt_layout_options o=options(25);
    amdt_layout *base=build(d,o),*l,*tiny,*bad=NULL;
    const amdt_line *header;
    amdt_action a;
    CHECK(amdt_layout_line_count(base)==2);
    o.code_header_height=8; o.code_action_width=10;
    l=build(d,o); CHECK(amdt_layout_line_count(l)==4);
    CHECK(amdt_layout_fragment_count(l)==amdt_layout_fragment_count(base));
    header=amdt_layout_line(l,0);
    CHECK(header->flags&AMDT_LINE_CODE_HEADER);
    CHECK(amdt_action_at(l,header->width-11,header->y).kind==AMDT_ACTION_NONE);
    a=amdt_action_at(l,header->width-10,header->y);
    CHECK(a.kind==AMDT_ACTION_COPY_CODE && a.document==d);
    CHECK(amdt_action_at(l,header->width-10,header->y+header->ascent).kind==AMDT_ACTION_NONE);
    o.width=1; tiny=build(d,o);
    CHECK(amdt_layout_line(tiny,0)->flags&AMDT_LINE_OVERFLOW);
    CHECK(amdt_layout_width(tiny)>=10);
    o.code_action_width=0;
    CHECK(amdt_layout_build(d,&o,&bad)==AMDT_INVALID_ARGUMENT && !bad);
    amdt_layout_free(base); amdt_layout_free(l); amdt_layout_free(tiny); amdt_free(d);
}
int main(void)
{
    unsigned count=0;
    RUN(words_and_reflow); RUN(styles_and_word_boundaries); RUN(utf8_clusters_and_tiny_window);
    RUN(breaks_and_literals); RUN(code_tabs_and_horizontal_overflow); RUN(inline_code_tabs); RUN(subtrees_and_joined_units);
    RUN(code_header_geometry); RUN(list_quote_rule); RUN(table_columns_align); RUN(table_wrap_overflow_empty); RUN(table_limits);
    RUN(empty_document); RUN(invalid_provider_and_zero_width);
    RUN(limits_cancel_and_existing_layout); RUN(allocation_failures); RUN(soft_break_provider); RUN(table_allocation_and_cancel); RUN(table_stress); RUN(stress_reflow); RUN(long_word_and_deep_nesting);
    printf("%u layout groups passed\n",count);
    return 0;
}
