#include "amdt_hb.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while (0)
#define RUN(f) do { f(); puts("PASS " #f); ++groups; } while (0)

static amdt_hb_font *latin,*bold,*large,*cjk,*indic,*emoji;
static amdt_hb_font *load_font(const char *name,unsigned size)
{
    FILE *fp=fopen(name,"rb");
    long n;
    void *bytes;
    amdt_hb_font *font=NULL;
    CHECK(fp && !fseek(fp,0,SEEK_END));
    n=ftell(fp); CHECK(n>0 && n<=64L*1024*1024);
    CHECK(!fseek(fp,0,SEEK_SET));
    bytes=malloc((size_t)n); CHECK(bytes && fread(bytes,1,(size_t)n,fp)==(size_t)n);
    CHECK(!fclose(fp));
    CHECK(amdt_hb_font_create(bytes,(size_t)n,0,size,&font)==AMDT_OK && font);
    /* Provider must own its font bytes. */
    memset(bytes,0,(size_t)n); free(bytes);
    return font;
}
static amdt_hb_run *shape(const amdt_hb_font *font,const char *s)
{
    amdt_hb_run *r=NULL;
    uint32_t i;
    int64_t total=0;
    CHECK(amdt_hb_shape(font,s,strlen(s),AMDT_HB_AUTO,&r)==AMDT_OK && r);
    for(i=0;i<r->count;++i) {
        amdt_hb_glyph *g=&r->glyphs[i];
        CHECK(g->cluster<strlen(s) && ((unsigned char)s[g->cluster]&0xc0u)!=0x80u);
        if(i) CHECK(r->direction==AMDT_HB_RTL?g->cluster<=r->glyphs[i-1].cluster:
                                             g->cluster>=r->glyphs[i-1].cluster);
        total+=g->x_advance;
    }
    CHECK(total==r->x_advance);
    return r;
}
static void ligature_and_kerning(void)
{
    amdt_hb_run *f=shape(latin,"office"),*av=shape(latin,"AV"),
                *a=shape(latin,"A"),*v=shape(latin,"V");
    CHECK(!f->missing && f->count<6);
    CHECK(!av->missing && av->x_advance<a->x_advance+v->x_advance);
    printf("  office: %u glyphs for 6 chars; AV: %lld vs separate %lld (1/64 px)\n",
           f->count,(long long)av->x_advance,(long long)(a->x_advance+v->x_advance));
    amdt_hb_run_free(f); amdt_hb_run_free(av); amdt_hb_run_free(a); amdt_hb_run_free(v);
}
static void combining_and_portuguese(void)
{
    amdt_hb_run *a=shape(latin,"a\xcc\x81"),*b=shape(latin,"á"),*c=shape(latin,"ação");
    CHECK(a->count==1 && b->count==1 && !a->missing && !b->missing);
    CHECK(a->glyphs[0].glyph==b->glyphs[0].glyph && a->x_advance==b->x_advance);
    CHECK(!c->missing && c->count==4);
    amdt_hb_run_free(a); amdt_hb_run_free(b); amdt_hb_run_free(c);
}
static void arabic(void)
{
    amdt_hb_run *r=shape(latin,"سلام");
    CHECK(!r->missing && r->direction==AMDT_HB_RTL && r->count<4);
    CHECK(r->glyphs[0].cluster>r->glyphs[r->count-1].cluster);
    printf("  Arabic: %u glyphs, RTL, logical clusters",r->count);
    for(uint32_t i=0;i<r->count;++i) printf(" %u",r->glyphs[i].cluster);
    putchar('\n'); amdt_hb_run_free(r);
}
static void indic_cjk_emoji(void)
{
    amdt_hb_run *i=shape(indic,"क्षि"),*c=shape(cjk,"漢字"),*e=shape(emoji,"👩‍💻");
    CHECK(!i->missing && i->count>0 && i->count<4);
    CHECK(!c->missing && c->count==2 && c->x_advance>0);
    CHECK(!e->missing && e->count==1 && e->glyphs[0].cluster==0);
    printf("  Devanagari: %u glyphs; CJK: %u; emoji ZWJ: %u\n",i->count,c->count,e->count);
    amdt_hb_run_free(i); amdt_hb_run_free(c); amdt_hb_run_free(e);
}
static const amdt_hb_font *select_font(void *context,amdt_style style)
{
    (void)context;
    if(style.heading_level) return large;
    if(style.flags&AMDT_STYLE_STRONG) return bold;
    return latin;
}
static void real_layout(void)
{
    amdt_document *d=NULL;
    amdt_layout *wide=NULL,*narrow=NULL;
    amdt_hb_measure_context ctx={NULL,select_font};
    amdt_layout_options o;
    amdt_hb_run *word=shape(latin,"office");
    const char *s="# Título\n\noffice AV **ação**";
    uint32_t i;
    CHECK(amdt_parse(s,strlen(s),NULL,&d)==AMDT_OK);
    amdt_layout_options_init(&o);
    o.width=640*64; o.indent=24*64; o.block_gap=5*64;
    o.min_ascent=1; o.min_descent=1;
    o.measure=amdt_hb_measure; o.measure_context=&ctx;
    CHECK(amdt_layout_build(d,&o,&wide)==AMDT_OK);
    CHECK(amdt_layout_line_count(wide)==2);
    for(i=0;i<amdt_layout_fragment_count(wide);++i) {
        const amdt_fragment *f=amdt_layout_fragment(wide,i);
        const amdt_node *node=amdt_get_node(d,f->node);
        amdt_view v=amdt_string(d,node->text);
        amdt_hb_run *r=NULL;
        const char *p=(f->flags&AMDT_FRAGMENT_SPACE)?" ":v.data+f->offset;
        size_t n=(f->flags&AMDT_FRAGMENT_SPACE)?1:f->length;
        CHECK(amdt_hb_shape(select_font(NULL,f->style),p,n,AMDT_HB_AUTO,&r)==AMDT_OK);
        CHECK(!r->missing && (int64_t)f->advance==r->x_advance && f->ascent==r->ascent);
        amdt_hb_run_free(r);
    }
    CHECK(amdt_layout_line(wide,0)->ascent>amdt_layout_line(wide,1)->ascent);
    o.width=(uint32_t)word->x_advance;
    CHECK(amdt_layout_build(d,&o,&narrow)==AMDT_OK);
    CHECK(amdt_layout_line_count(narrow)>amdt_layout_line_count(wide));
    /* The complete shaped office span must stay indivisible, even if narrow. */
    o.width=1;
    amdt_layout_free(narrow);
    CHECK(amdt_layout_build(d,&o,&narrow)==AMDT_OK);
    CHECK(amdt_layout_line(narrow,1)->flags&AMDT_LINE_OVERFLOW);
    printf("  real-font reflow: width 640 px -> width 1/64 px, %u -> %u lines\n",
           amdt_layout_line_count(wide),amdt_layout_line_count(narrow));
    amdt_layout_free(narrow); amdt_layout_free(wide); amdt_free(d); amdt_hb_run_free(word);
}
static void explicit_rejections(void)
{
    amdt_hb_run *r=NULL;
    amdt_hb_font *bad=NULL;
    amdt_hb_measure_context ctx={NULL,select_font};
    amdt_metrics m;
    amdt_style s={0,0};
    CHECK(amdt_hb_shape(latin,"\xc0\xaf",2,AMDT_HB_AUTO,&r)==AMDT_INVALID_UTF8 && !r);
    CHECK(amdt_hb_shape(latin,"",(size_t)AMDT_SPAN_LIMIT+1,AMDT_HB_AUTO,&r)==AMDT_LIMIT && !r);
    CHECK(amdt_hb_font_create("bad",3,0,16,&bad)!=AMDT_OK && !bad);
    r=shape(latin,"\xf4\x8f\xbf\xbf"); CHECK(r->missing>0); amdt_hb_run_free(r);
    r=shape(latin,""); CHECK(!r->count && !r->x_advance); amdt_hb_run_free(r);
    CHECK(amdt_hb_shape_ltr_span(latin,"漢",strlen("漢"),&r)==AMDT_OK && r && r->missing);
    amdt_hb_run_free(r); r=NULL;
    CHECK(amdt_hb_shape_ltr_span(cjk,"漢",strlen("漢"),&r)==AMDT_OK && r && !r->missing);
    amdt_hb_run_free(r); r=NULL;
    CHECK(amdt_hb_shape_ltr_span(latin,"a漢",strlen("a漢"),&r)==AMDT_RENDER_ERROR && !r);
    CHECK(amdt_hb_shape_ltr_span(latin,"\xc0\xaf",2,&r)==AMDT_INVALID_UTF8 && !r);
    CHECK(amdt_hb_cjk_span("漢字（中文）。",strlen("漢字（中文）。")));
    CHECK(amdt_hb_cjk_span("ひらがな",strlen("ひらがな")));
    CHECK(amdt_hb_cjk_span("カタカナ",strlen("カタカナ")));
    CHECK(!amdt_hb_cjk_span("漢字かな",strlen("漢字かな")));
    CHECK(!amdt_hb_cjk_span("a漢",strlen("a漢")) && !amdt_hb_cjk_span("a",1));
    CHECK(!amdt_hb_measure(&ctx,"سلام",strlen("سلام"),s,&m));
    CHECK(!amdt_hb_measure(&ctx,"aسلام",strlen("aسلام"),s,&m));
    CHECK(!amdt_hb_measure(&ctx,"a漢",strlen("a漢"),s,&m));
    CHECK(!amdt_hb_measure(&ctx,"a\xe2\x80\xaf" "\xe2\x80\xae",7,s,&m));
    CHECK(!amdt_hb_measure(&ctx,"\t",1,s,&m));
    CHECK(!amdt_hb_measure(&ctx,"\xf4\x8f\xbf\xbf",4,s,&m));
}
int main(int argc,char **argv)
{
    unsigned groups=0;
    if(argc!=6) {
        fprintf(stderr,"usage: %s DejaVuSans.ttf DejaVuSans-Bold.ttf NotoSansCJK.ttc NotoSansDevanagari.ttf NotoColorEmoji.ttf\n",argv[0]);
        return 2;
    }
    latin=load_font(argv[1],20); bold=load_font(argv[2],20); large=load_font(argv[2],32);
    cjk=load_font(argv[3],20); indic=load_font(argv[4],20); emoji=load_font(argv[5],20);
    RUN(ligature_and_kerning); RUN(combining_and_portuguese); RUN(arabic);
    RUN(indic_cjk_emoji); RUN(real_layout); RUN(explicit_rejections);
    amdt_hb_font_free(emoji); amdt_hb_font_free(indic); amdt_hb_font_free(cjk);
    amdt_hb_font_free(large); amdt_hb_font_free(bold); amdt_hb_font_free(latin);
    printf("%u real-font shaping/layout test groups passed\n",groups);
    return 0;
}
