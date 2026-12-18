#include "../tools/host_fonts.h"
#include <cairo.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while (0)
#define RUN(f) do { f(); puts("PASS " #f); ++groups; } while (0)

static host_fonts fonts;
static const char *font_dir;

static amdt_document *parse(const char *s)
{
    amdt_document *d=NULL;
    amdt_options o;
    amdt_options_init(&o); o.gfm=1;
    CHECK(amdt_parse(s,strlen(s),&o,&d)==AMDT_OK && d);
    return d;
}
static amdt_cairo_page *page(const amdt_document *d,uint32_t width)
{
    amdt_cairo_page *p=NULL;
    CHECK(amdt_cairo_page_build(d,&fonts.fonts,width,&p)==AMDT_OK && p);
    return p;
}
static amdt_cairo_bitmap *render(const amdt_cairo_page *p,uint32_t w,uint32_t h,uint32_t x,uint32_t y)
{
    amdt_cairo_bitmap *b=NULL;
    CHECK(amdt_cairo_render(p,w,h,x,y,&b)==AMDT_OK && b);
    CHECK(amdt_cairo_bitmap_width(b)==w && amdt_cairo_bitmap_height(b)==h);
    return b;
}
static uint32_t pixel(const amdt_cairo_bitmap *b,uint32_t x,uint32_t y)
{
    uint32_t word=0;
    CHECK(amdt_cairo_bitmap_pixel(b,x,y,&word)==AMDT_OK);
    CHECK(word>>24==255u); /* opaque background and compositing */
    return word;
}
static unsigned colored(const amdt_cairo_bitmap *b,unsigned x0,unsigned y0,unsigned x1,unsigned y1)
{
    unsigned x,y,count=0;
    for(y=y0;y<y1;++y) for(x=x0;x<x1;++x) if(pixel(b,x,y)!=0xffffffffu) ++count;
    return count;
}
static void empty_and_bounds(void)
{
    amdt_document *d=parse("");
    amdt_cairo_page *p=page(d,100);
    amdt_cairo_bitmap *b=render(p,100,40,0,0),*out=NULL;
    uint32_t word;
    CHECK(!colored(b,0,0,100,40));
    CHECK(amdt_cairo_render(p,4097,10,0,0,&out)==AMDT_LIMIT && !out);
    CHECK(amdt_cairo_render(p,0,10,0,0,&out)==AMDT_INVALID_ARGUMENT && !out);
    CHECK(amdt_cairo_render(p,1,1,UINT32_MAX,0,&out)==AMDT_LIMIT && !out);
    CHECK(amdt_cairo_bitmap_pixel(b,100,0,&word)==AMDT_INVALID_ARGUMENT);
    amdt_cairo_bitmap_free(b); amdt_cairo_page_free(p); amdt_free(d);
}
static const char fixture[]="# Título\n\noffice AV **ação** *itálico* ~~riscado~~ [link](https://example.org/)\n\n"
    "> citação\n\n3. item\n4. item\n\n- [x] feito\n\n---\n\n```\na = 1;\n```\n";
static void actual_pixels(void)
{
    amdt_document *d=parse(fixture);
    amdt_cairo_page *p=page(d,420);
    uint32_t h=amdt_cairo_page_height(p);
    amdt_cairo_bitmap *b=render(p,420,h,0,0);
    const amdt_layout *l=amdt_cairo_page_layout(p);
    unsigned x,y,blue=0,gray=0;
    unsigned char const *raw;
    size_t stride;
    CHECK(h>100 && h<500);
    CHECK(colored(b,0,0,420,h)>1000);
    CHECK(!colored(b,0,0,420,5));
    CHECK(amdt_layout_line(l,0)->ascent>amdt_layout_line(l,1)->ascent);
    for(y=0;y<h;++y) for(x=0;x<420;++x) {
        uint32_t w=pixel(b,x,y),r=(w>>16)&255u,g=(w>>8)&255u,bl=w&255u;
        if(bl>r+40 && bl>g+40) ++blue;
        if(r>=235 && r<=242 && g>=240 && g<=247 && bl>=244 && bl<=250) ++gray;
    }
    CHECK(blue>20 && gray>500); /* hyperlink and code background */
    raw=amdt_cairo_bitmap_data(b,&stride);
    CHECK(raw && stride>=420*4u);
    printf("  %u blue link pixels, %u code background pixels, stride %zu\n",blue,gray,stride);
    amdt_cairo_bitmap_free(b); amdt_cairo_page_free(p); amdt_free(d);
}
static void deterministic_crop_and_scroll(void)
{
    amdt_document *d=parse(fixture);
    amdt_cairo_page *p=page(d,420);
    uint32_t h=amdt_cairo_page_height(p);
    amdt_cairo_bitmap *full=render(p,420,h,0,0),*repeat=render(p,420,h,0,0),
                      *view=render(p,150,100,45,35);
    size_t a,b;
    const unsigned char *pa=amdt_cairo_bitmap_data(full,&a),*pb=amdt_cairo_bitmap_data(repeat,&b);
    unsigned x,y,ink=0;
    CHECK(a==b && !memcmp(pa,pb,a*h));
    CHECK(h>135);
    for(y=0;y<100;++y) for(x=0;x<150;++x) {
        uint32_t w=pixel(view,x,y);
        CHECK(w==pixel(full,x+45,y+35));
        if(w!=0xffffffffu) ++ink;
    }
    CHECK(ink>100);
    printf("  15000 scrolled viewport pixels match full image\n");
    amdt_cairo_bitmap_free(view); amdt_cairo_bitmap_free(repeat); amdt_cairo_bitmap_free(full);
    amdt_cairo_page_free(p); amdt_free(d);
}
static void width_reflow_and_lifetime(void)
{
    amdt_document *d=parse(fixture);
    amdt_cairo_page *wide=page(d,600),*narrow=page(d,160);
    const amdt_layout *a=amdt_cairo_page_layout(wide),*b=amdt_cairo_page_layout(narrow);
    amdt_cairo_bitmap *im=render(narrow,160,amdt_cairo_page_height(narrow),0,0);
    CHECK(amdt_layout_line_count(b)>amdt_layout_line_count(a));
    CHECK(amdt_cairo_page_height(narrow)>amdt_cairo_page_height(wide));
    printf("  %u -> %u lines at 600 -> 160 px\n",amdt_layout_line_count(a),amdt_layout_line_count(b));
    amdt_cairo_page_free(wide); amdt_cairo_page_free(narrow); amdt_free(d);
    CHECK(colored(im,0,0,160,amdt_cairo_bitmap_height(im))>1000);
    amdt_cairo_bitmap_free(im);
}
static void table_pixels_and_horizontal_scroll(void)
{
    amdt_document *d=parse("| Nome | Centro | Valor |\n| :--- | :---: | ---: |\n| **Documento** | várias palavras aqui | 12345 |\n| [Link](url) | | 8 |");
    amdt_cairo_page *p=page(d,160);
    const amdt_layout *l=amdt_cairo_page_layout(p);
    uint32_t height=amdt_cairo_page_height(p),width=(amdt_layout_width(l)+63)/64+24;
    amdt_cairo_bitmap *full,*crop;
    const amdt_cell_box *a=amdt_layout_cell(l,0),*b=amdt_layout_cell(l,1),*c=amdt_layout_cell(l,2);
    unsigned x,y,ink=0;
    CHECK(amdt_layout_cell_count(l)==9 && width>160 && width<4096);
    CHECK(a->height==b->height && b->height==c->height && a->x+a->width==b->x);
    CHECK(a->flags&AMDT_CELL_HEADER);
    full=render(p,width,height,0,0);
    crop=render(p,120,height,35,0);
    /* Header fill at a padded interior pixel, not border or glyph ink. */
    CHECK(pixel(full,14,14)!=0xffffffffu);
    for(y=0;y<height;++y) for(x=0;x<120;++x) {
        uint32_t word=pixel(crop,x,y);
        CHECK(word==pixel(full,x+35,y));
        if(word!=0xffffffffu) ++ink;
    }
    CHECK(ink>1000);
    printf("  table natural minimum %u px at 160 px page; %u horizontal crop pixels match\n",width,120*height);
    amdt_cairo_bitmap_free(crop); amdt_cairo_bitmap_free(full); amdt_cairo_page_free(p); amdt_free(d);
}
static void fenced_code_pixels_and_tabs(void)
{
    const char *tilde="~~~c\nint\talpha = 1;\n// long source line with a horizontal scroll requirement\n~~~\n\n`a\tb`";
    const char *backtick="```c\nint\talpha = 1;\n// long source line with a horizontal scroll requirement\n```\n\n`a\tb`";
    amdt_document *a=parse(tilde),*b=parse(backtick);
    amdt_cairo_page *p=page(a,160),*q=page(b,160);
    const amdt_layout *l=amdt_cairo_page_layout(p);
    uint32_t w=(amdt_layout_width(l)+63)/64+24,h=amdt_cairo_page_height(p);
    amdt_cairo_bitmap *x=render(p,w,h,0,0),*y=render(q,w,h,0,0),*crop=render(p,100,h,50,0);
    size_t stride1,stride2;
    const unsigned char *data1=amdt_cairo_bitmap_data(x,&stride1),*data2=amdt_cairo_bitmap_data(y,&stride2);
    uint32_t i,j,tabs=0,code_lines=0,different=0,max_delta=0;
    CHECK(w>160 && w<4096 && stride1==stride2 && h==amdt_cairo_page_height(q));
    CHECK(!memcmp(data1,data2,stride1*h)); /* identical fence output */
    for(i=0;i<amdt_layout_fragment_count(l);++i) {
        const amdt_fragment *f=amdt_layout_fragment(l,i);
        if(f->flags&AMDT_FRAGMENT_TAB) { CHECK(f->advance>0); ++tabs; }
    }
    for(i=0;i<amdt_layout_line_count(l);++i)
        if(amdt_get_node(a,amdt_layout_line(l,i)->block)->kind==AMDT_CODE_BLOCK) ++code_lines;
    CHECK(tabs==2 && code_lines==2);
    CHECK(amdt_layout_line(l,1)->flags&AMDT_LINE_OVERFLOW);
    /* Cairo may vary edge antialiasing by a few channel levels on a long
     * clipped glyph run. Reject meaningful geometry/ink differences rather
     * than claiming identical rasterization across viewport/host versions. */
    for(j=0;j<h;++j) for(i=0;i<100;++i) {
        uint32_t u=pixel(crop,i,j),v=pixel(x,i+50,j),shift;
        if(u!=v) ++different;
        for(shift=0;shift<24;shift+=8) {
            unsigned a8=(u>>shift)&255u,b8=(v>>shift)&255u;
            unsigned delta=a8>b8?a8-b8:b8-a8;
            if(delta>max_delta) max_delta=delta;
        }
    }
    CHECK(different<=100*h/100 && max_delta<=16);
    printf("  equivalent fence pixels: %u x %u; %u tab fragments; crop %u/%u exact, max channel delta %u\n",
           w,h,tabs,100*h-different,100*h,max_delta);
    amdt_cairo_bitmap_free(crop); amdt_cairo_bitmap_free(y); amdt_cairo_bitmap_free(x);
    amdt_cairo_page_free(q); amdt_cairo_page_free(p); amdt_free(b); amdt_free(a);
}
static void font_and_profile_failures(void)
{
    amdt_cairo_font *f=NULL;
    amdt_cairo_page *p=NULL;
    amdt_document *rtl=parse("سلام"),*missing=parse("\xf4\x8f\xbf\xbf");
    CHECK(amdt_cairo_font_create("bad",3,0,16,&f)!=AMDT_OK && !f);
    CHECK(amdt_cairo_font_create("bad",3,0,513,&f)==AMDT_INVALID_ARGUMENT && !f);
    CHECK(amdt_cairo_page_build(rtl,&fonts.fonts,300,&p)!=AMDT_OK && !p);
    CHECK(amdt_cairo_page_build(missing,&fonts.fonts,300,&p)!=AMDT_OK && !p);
    CHECK(amdt_cairo_page_build(rtl,&fonts.fonts,4097,&p)==AMDT_LIMIT && !p);
    amdt_free(rtl); amdt_free(missing);
}
static void isolated_font_lifetime(void)
{
    unsigned i;
    amdt_document *d=parse("office AV — ação");
    for(i=0;i<3;++i) {
        host_fonts temporary;
        amdt_cairo_page *p=NULL;
        amdt_cairo_bitmap *b;
        /* Test with an entirely new font portfolio while Cairo may retain
         * scaled-font cache entries from previously destroyed wrappers. */
        CHECK(host_fonts_load(font_dir,&temporary)==AMDT_OK);
        CHECK(amdt_cairo_page_build(d,&temporary.fonts,200,&p)==AMDT_OK);
        b=render(p,200,80,0,0);
        amdt_cairo_page_free(p); host_fonts_free(&temporary);
        CHECK(colored(b,0,0,200,80)>100); amdt_cairo_bitmap_free(b);
    }
    amdt_free(d);
}
int main(int argc,char **argv)
{
    unsigned groups=0;
    if(argc!=2) { fprintf(stderr,"usage: %s dejavu-font-dir\n",argv[0]); return 2; }
    font_dir=argv[1]; CHECK(host_fonts_load(font_dir,&fonts)==AMDT_OK);
    RUN(empty_and_bounds); RUN(actual_pixels); RUN(deterministic_crop_and_scroll);
    RUN(width_reflow_and_lifetime); RUN(table_pixels_and_horizontal_scroll); RUN(fenced_code_pixels_and_tabs); RUN(font_and_profile_failures);
    RUN(isolated_font_lifetime);
    host_fonts_free(&fonts);
    cairo_debug_reset_static_data(); /* process-local test cleanup only */
    printf("%u Cairo renderer test groups passed\n",groups);
    return 0;
}
