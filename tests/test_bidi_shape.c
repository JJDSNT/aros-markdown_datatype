#include "amdt_cairo_bidi.h"
#include "../tools/host_fonts.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if(!(x)) { fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while(0)
#define RUN(f) do { f(); puts("PASS " #f); ++groups; } while(0)

static amdt_hb_font *regular,*bold,*cjk;
static host_fonts cairo_fonts;
static const char *png_path;
static amdt_hb_font *load_hb(const char *path)
{
    unsigned char *bytes=NULL;
    size_t n=0;
    amdt_hb_font *f=NULL;
    CHECK(read_bytes(path,64u*1024u*1024u,&bytes,&n)==AMDT_OK);
    CHECK(amdt_hb_font_create(bytes,n,0,16,&f)==AMDT_OK);
    free(bytes); return f;
}
static const amdt_hb_font *select_hb(void *ctx,amdt_style style,uint32_t candidate,const void **cookie)
{
    const amdt_hb_font *f=NULL;
    (void)ctx;
    if(candidate==0) f=(style.flags&AMDT_STYLE_STRONG)?bold:regular;
    if(candidate==1) f=cjk;
    *cookie=f; return f;
}
static const amdt_bidi_shape_fonts fonts={NULL,select_hb,NULL,0};

typedef struct {
    amdt_document *doc;
    amdt_display *display;
    amdt_bidi_shape_analysis *analysis;
} fixture;
static fixture build(const char *md,amdt_bidi_direction dir)
{
    fixture f={0};
    amdt_options o;
    amdt_options_init(&o); o.gfm=1;
    CHECK(amdt_parse(md,strlen(md),&o,&f.doc)==AMDT_OK);
    CHECK(amdt_display_build(f.doc,amdt_get_node(f.doc,0)->first_child,NULL,&f.display)==AMDT_OK);
    CHECK(amdt_bidi_shape_analyze(f.display,dir,&f.analysis)==AMDT_OK);
    return f;
}
static void release(fixture *f)
{
    amdt_bidi_shape_analysis_free(f->analysis); amdt_display_free(f->display); amdt_free(f->doc);
}
static amdt_bidi_shaped_line *shape(fixture *f,uint32_t paragraph)
{
    const amdt_bidi_paragraph *p=amdt_bidi_get_paragraph(amdt_bidi_shape_resolved(f->analysis),paragraph);
    amdt_bidi_shaped_line *l=NULL;
    CHECK(p && amdt_bidi_shape_line(f->analysis,paragraph,p->offset,p->length-p->separator_bytes,&fonts,&l)==AMDT_OK);
    return l;
}
/* Each byte in a line covered once, x monotone, glyph clusters logical
 * within the item even when items and glyphs are in RTL visual order. */
static void validate(const fixture *f,const amdt_bidi_shaped_line *l,uint32_t start,uint32_t length)
{
    unsigned char *seen=calloc(length,1);
    uint32_t i,x=0;
    CHECK(seen && amdt_bidi_shaped_count(l)>0);
    for(i=0;i<amdt_bidi_shaped_count(l);i++) {
        const amdt_bidi_shaped_item *t=amdt_bidi_shaped_get(l,i);
        uint32_t j;
        amdt_selection sel;
        CHECK(t->offset>=start && t->offset+t->length<=start+length);
        CHECK(t->x==x && t->run->x_advance>=0 && !t->run->missing);
        CHECK(t->run->direction==(t->level&1?AMDT_HB_RTL:AMDT_HB_LTR));
        for(j=0;j<t->length;j++) CHECK(!seen[t->offset-start+j]++);
        for(j=0;j<t->run->count;j++) {
            CHECK(t->run->glyphs[j].cluster<t->length);
            if(j) CHECK(t->level&1 ? t->run->glyphs[j].cluster<=t->run->glyphs[j-1].cluster :
                                      t->run->glyphs[j].cluster>=t->run->glyphs[j-1].cluster);
        }
        CHECK(amdt_display_selection(f->display,t->offset,t->offset+t->length,&sel)==AMDT_OK);
        x+=(uint32_t)t->run->x_advance;
    }
    for(i=0;i<length;i++) CHECK(seen[i]==1);
    CHECK(x==amdt_bidi_shaped_width(l));
    free(seen);
}
static void visual_order_and_style(void)
{
    fixture f=build("ABC [א**ב**ג](#) 123 XYZ",AMDT_BIDI_LTR);
    amdt_bidi_shaped_line *l=shape(&f,0);
    amdt_view v=amdt_display_text(f.display);
    uint32_t i,links=0,last=UINT32_MAX,digits_x=UINT32_MAX,hebrew_x=UINT32_MAX;
    validate(&f,l,0,(uint32_t)v.length);
    for(i=0;i<amdt_bidi_shaped_count(l);i++) {
        const amdt_bidi_shaped_item *t=amdt_bidi_shaped_get(l,i);
        if(t->offset==11) { CHECK(!(t->level&1)); digits_x=t->x; }
        if(t->link!=AMDT_NONE) {
            CHECK(t->level&1);
            CHECK(t->offset<last); last=t->offset; links++;
            if(hebrew_x==UINT32_MAX) hebrew_x=t->x;
            if(t->offset==6) CHECK(t->face_cookie==bold);
            else CHECK(t->face_cookie==regular);
        }
    }
    CHECK(links==3 && digits_x<hebrew_x);
    /* Whole logical copy preserves source display order, not visual order. */
    {
        amdt_selection sel; char copy[128]; size_t n;
        CHECK(amdt_display_selection(f.display,0,(uint32_t)v.length,&sel)==AMDT_OK);
        CHECK(amdt_selection_copy(f.doc,&sel,copy,sizeof(copy),&n)==AMDT_OK);
        CHECK(n==v.length && !memcmp(copy,v.data,n));
    }
    release(&f); /* shaped result owns glyphs, not source projection */
    CHECK(amdt_bidi_shaped_get(l,0)->run->count>0);
    amdt_bidi_shaped_line_free(l);
}
static void contextual_arabic(void)
{
    fixture f=build("ب[ب](#)ب",AMDT_BIDI_AUTO_LTR);
    amdt_bidi_shaped_line *l=shape(&f,0);
    amdt_hb_run *whole=NULL,*isolated=NULL,*r=NULL;
    uint32_t i;
    const char *txt="ببب";
    CHECK(amdt_hb_shape(regular,txt,strlen(txt),AMDT_HB_RTL,&whole)==AMDT_OK && whole->count==3);
    CHECK(amdt_hb_shape(regular,"ب",strlen("ب"),AMDT_HB_RTL,&isolated)==AMDT_OK);
    CHECK(amdt_bidi_shaped_count(l)==3);
    validate(&f,l,0,6);
    for(i=0;i<3;i++) {
        const amdt_bidi_shaped_item *t=amdt_bidi_shaped_get(l,i);
        CHECK(t->offset==4-2*i && t->run->count==1);
        CHECK(t->run->glyphs[0].glyph==whole->glyphs[i].glyph);
        CHECK(t->run->glyphs[0].glyph!=isolated->glyphs[0].glyph);
    }
    /* Explicitly exercise contextual range validity and relative clusters. */
    CHECK(amdt_hb_shape_range(regular,txt,6,2,2,AMDT_HB_RTL,0x41726162u,&r)==AMDT_OK);
    CHECK(r->glyphs[0].cluster==0 && r->glyphs[0].glyph==whole->glyphs[1].glyph);
    amdt_hb_run_free(r);
    CHECK(amdt_hb_shape_range(regular,txt,6,1,2,AMDT_HB_RTL,0x41726162u,&r)==AMDT_INVALID_ARGUMENT && !r);
    CHECK(amdt_hb_shape_range(regular,txt,6,2,2,AMDT_HB_AUTO,0x41726162u,&r)==AMDT_INVALID_ARGUMENT && !r);
    amdt_hb_run_free(whole); amdt_hb_run_free(isolated);
    amdt_bidi_shaped_line_free(l); release(&f);
}
static void mirror_and_line_range(void)
{
    fixture f=build("א(ב) ג",AMDT_BIDI_RTL);
    amdt_bidi_shaped_line *l=shape(&f,0),*part=NULL;
    amdt_hb_run *left=NULL,*right=NULL;
    uint32_t i,mirrored=0;
    CHECK(amdt_hb_shape(regular,"(",1,AMDT_HB_LTR,&left)==AMDT_OK);
    CHECK(amdt_hb_shape(regular,")",1,AMDT_HB_LTR,&right)==AMDT_OK);
    CHECK(left->glyphs[0].glyph!=right->glyphs[0].glyph);
    for(i=0;i<amdt_bidi_shaped_count(l);i++) {
        const amdt_bidi_shaped_item *t=amdt_bidi_shaped_get(l,i);
        uint32_t j;
        for(j=0;j<t->run->count;j++) {
            uint32_t off=t->offset+t->run->glyphs[j].cluster;
            if(off==2) { CHECK(t->run->glyphs[j].glyph==right->glyphs[0].glyph); mirrored++; }
            if(off==5) { CHECK(t->run->glyphs[j].glyph==left->glyphs[0].glyph); mirrored++; }
        }
    }
    CHECK(mirrored==2);
    CHECK(amdt_bidi_shape_line(f.analysis,0,3,3,&fonts,&part)==AMDT_OK);
    validate(&f,part,3,3); amdt_bidi_shaped_line_free(part);
    CHECK(amdt_bidi_shape_line(f.analysis,0,1,1,&fonts,&part)==AMDT_INVALID_ARGUMENT && !part);
    CHECK(amdt_bidi_shape_line(f.analysis,0,0,100,&fonts,&part)==AMDT_INVALID_ARGUMENT && !part);
    amdt_hb_run_free(left); amdt_hb_run_free(right); amdt_bidi_shaped_line_free(l); release(&f);
}
static void grapheme_and_fallback(void)
{
    fixture f=build("[a](#)́漢",AMDT_BIDI_LTR);
    amdt_bidi_shaped_line *l=shape(&f,0),*part=NULL;
    const amdt_bidi_shaped_item *t=amdt_bidi_shaped_get(l,0);
    CHECK(amdt_bidi_shaped_count(l)==2);
    CHECK(t->length==3 && t->link==AMDT_NONE && !(t->style.flags&AMDT_STYLE_LINK));
    CHECK(t->run->count==1 && t->run->glyphs[0].cluster==0 && t->face_cookie==regular);
    t=amdt_bidi_shaped_get(l,1);
    CHECK(t->offset==3 && t->length==3 && t->face_cookie==cjk);
    CHECK(amdt_bidi_shape_line(f.analysis,0,0,1,&fonts,&part)==AMDT_INVALID_ARGUMENT && !part);
    validate(&f,l,0,6);
    amdt_bidi_shaped_line_free(l); release(&f);
}
static void paragraph_break_and_restricted_controls(void)
{
    fixture f=build("abc  \nאב",AMDT_BIDI_AUTO_LTR);
    amdt_bidi_shaped_line *l=shape(&f,1),*bad=NULL;
    CHECK(amdt_bidi_get_paragraph(amdt_bidi_shape_resolved(f.analysis),1)->base_level==1);
    validate(&f,l,4,4);
    CHECK(amdt_bidi_shape_line(f.analysis,0,0,4,&fonts,&bad)==AMDT_INVALID_ARGUMENT && !bad);
    amdt_bidi_shaped_line_free(l); release(&f);
    f=build("abc \xe2\x80\xae אב",AMDT_BIDI_AUTO_LTR);
    /* A directional control is invisible and without width; its effect is in
     * the levels, also for a physical line that does not contain it. */
    {
        uint32_t i,n=(uint32_t)amdt_display_text(f.display).length;
        CHECK(amdt_bidi_shape_line(f.analysis,0,0,n,&fonts,&bad)==AMDT_OK);
        for(i=0;i<amdt_bidi_shaped_count(bad);i++) CHECK(!amdt_bidi_shaped_get(bad,i)->substitute);
        amdt_bidi_shaped_line_free(bad);
        CHECK(amdt_bidi_shape_line(f.analysis,0,8,4,&fonts,&bad)==AMDT_OK);
        CHECK(amdt_bidi_shaped_get(bad,0)->level&1);
        amdt_bidi_shaped_line_free(bad);
    }
    release(&f);
}
static const amdt_hb_font *no_font(void *ctx,amdt_style style,uint32_t candidate,const void **cookie)
{
    (void)ctx; (void)style; (void)candidate; *cookie=NULL; return NULL;
}
static void limits_and_line_context(void)
{
    fixture f=build("ببب",AMDT_BIDI_RTL);
    amdt_bidi_shaped_line *l=NULL;
    amdt_hb_run *isolated=NULL;
    const amdt_bidi_shape_fonts missing={NULL,no_font,NULL,0};
    CHECK(amdt_hb_shape(regular,"ب",2,AMDT_HB_RTL,&isolated)==AMDT_OK);
    /* A physical line must never join to the next/previous line. */
    CHECK(amdt_bidi_shape_line(f.analysis,0,2,2,&fonts,&l)==AMDT_OK);
    CHECK(amdt_bidi_shaped_get(l,0)->run->glyphs[0].glyph==isolated->glyphs[0].glyph);
    amdt_bidi_shaped_line_free(l); amdt_hb_run_free(isolated);
    CHECK(amdt_bidi_shape_line(f.analysis,0,0,6,&missing,&l)==AMDT_RENDER_ERROR && !l);
    release(&f);
    {
        const char piece[]="[a](#)";
        size_t count=3000u,i; /* above the former 1024 items */
        char *md=malloc(count*(sizeof(piece)-1)+1);
        CHECK(md);
        for(i=0;i<count;i++) memcpy(md+i*(sizeof(piece)-1),piece,sizeof(piece)-1);
        md[count*(sizeof(piece)-1)]=0;
        f=build(md,AMDT_BIDI_LTR);
        CHECK(amdt_bidi_shape_line(f.analysis,0,0,(uint32_t)amdt_display_text(f.display).length,&fonts,&l)==AMDT_OK);
        CHECK(amdt_bidi_shaped_count(l)==count); amdt_bidi_shaped_line_free(l);
        release(&f); free(md);
    }
}
/* What no font has: one mark per grapheme, its neighbours untouched, the
 * original bytes still behind it. The portfolio here is DejaVu Sans only. */
static const amdt_hb_font *one_font(void *ctx,amdt_style style,uint32_t candidate,const void **cookie)
{ (void)ctx; (void)style; *cookie=regular; return candidate?NULL:regular; }
static void substitutes(void)
{
    static const struct { const char *text; uint32_t marks; } cases[]={
        {"abc",0},{"a漢b",1},{"漢字 x",2},{"שלום漢אב",1},{"x \xf3\xb0\x80\x80 y",1}, /* private use */
        {"ไทย",3},{"a\x01" "b",1},{"a\xc2\xad" "b",0},{"\xe2\x80\x8b",0},{"e\xcc\x81",0},{"`a\tb`",0}};
    const amdt_bidi_shape_fonts only={NULL,one_font,NULL,0};
    uint32_t i,j,k;
    for(i=0;i<sizeof(cases)/sizeof(cases[0]);i++) {
        fixture f=build(cases[i].text,AMDT_BIDI_AUTO_LTR);
        uint32_t n=(uint32_t)amdt_display_text(f.display).length,marks=0,covered=0;
        amdt_bidi_shaped_line *l=NULL,*again=NULL;
        unsigned char *faces=calloc(n,1);
        CHECK(faces && amdt_bidi_shape_line(f.analysis,0,0,n,&only,&l)==AMDT_OK);
        for(j=0;j<amdt_bidi_shaped_count(l);j++) {
            const amdt_bidi_shaped_item *it=amdt_bidi_shaped_get(l,j);
            covered+=it->length;
            if(it->substitute==AMDT_SHAPED_MISSING) marks+=it->run->count;
            CHECK(!it->run->missing);
        }
        if(covered!=n || marks!=cases[i].marks) printf("  case %u: %u marks, %u of %u bytes\n",i,marks,covered,n);
        CHECK(covered==n && marks==cases[i].marks);
        for(k=0;k<2;k++) { /* filling the memory of faces, then using it */
            CHECK(amdt_bidi_shape_line_cached(f.analysis,0,0,n,&only,faces,&again)==AMDT_OK);
            CHECK(amdt_bidi_shaped_count(again)==amdt_bidi_shaped_count(l) &&
                  amdt_bidi_shaped_width(again)==amdt_bidi_shaped_width(l));
            amdt_bidi_shaped_line_free(again);
        }
        free(faces); amdt_bidi_shaped_line_free(l); release(&f);
    }
}
static void cairo_pixels(void)
{
    fixture f=build("AROS — [שלום](#) 123 **مرحبا** (2026) | Markdown",AMDT_BIDI_LTR);
    amdt_cairo_bitmap *bitmap=NULL,*repeat=NULL;
    uint32_t x,y,blue=0,dark=0,w=620,h=64;
    size_t a,b,n=amdt_display_text(f.display).length;
    const unsigned char *p,*q;
    CHECK(amdt_cairo_render_bidi_line(f.analysis,0,0,(uint32_t)n,&cairo_fonts.fonts,w,h,&bitmap)==AMDT_OK);
    CHECK(amdt_cairo_render_bidi_line(f.analysis,0,0,(uint32_t)n,&cairo_fonts.fonts,w,h,&repeat)==AMDT_OK);
    p=amdt_cairo_bitmap_data(bitmap,&a); q=amdt_cairo_bitmap_data(repeat,&b);
    CHECK(p && q && a==b && !memcmp(p,q,a*h));
    for(y=0;y<h;y++) for(x=0;x<w;x++) {
        uint32_t c;
        CHECK(amdt_cairo_bitmap_pixel(bitmap,x,y,&c)==AMDT_OK && (c>>24)==255);
        if((c&255)>((c>>16)&255)+30) blue++;
        else if(((c>>16)&255)<100 && ((c>>8)&255)<100) dark++;
    }
    CHECK(blue>30 && dark>100);
    CHECK(amdt_cairo_bitmap_png(bitmap,png_path)==AMDT_OK);
    printf("  Cairo line: %u blue link pixels, %u dark glyph pixels; deterministic raster\n",blue,dark);
    amdt_cairo_bitmap_free(bitmap); amdt_cairo_bitmap_free(repeat); release(&f);
}
int main(int argc,char **argv)
{
    unsigned groups=0;
    char path[4096];
    CHECK(argc==4); png_path=argv[3];
    CHECK(snprintf(path,sizeof(path),"%s/DejaVuSans.ttf",argv[1])>0);
    regular=load_hb(path);
    CHECK(snprintf(path,sizeof(path),"%s/DejaVuSans-Bold.ttf",argv[1])>0);
    bold=load_hb(path); cjk=load_hb(argv[2]);
    CHECK(host_fonts_load(argv[1],&cairo_fonts)==AMDT_OK);
    RUN(visual_order_and_style); RUN(contextual_arabic); RUN(mirror_and_line_range);
    RUN(grapheme_and_fallback); RUN(paragraph_break_and_restricted_controls); RUN(limits_and_line_context); RUN(substitutes); RUN(cairo_pixels);
    host_fonts_free(&cairo_fonts);
    amdt_hb_font_free(cjk); amdt_hb_font_free(bold); amdt_hb_font_free(regular);
    printf("%u bidi shaping/raster groups passed\n",groups);
    return 0;
}
