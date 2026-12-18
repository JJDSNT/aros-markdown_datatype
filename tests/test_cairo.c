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
    uint32_t i,j,tabs=0,code_lines=0,headers=0,different=0,max_delta=0;
    CHECK(w>160 && w<4096 && stride1==stride2 && h==amdt_cairo_page_height(q));
    CHECK(!memcmp(data1,data2,stride1*h)); /* identical fence output */
    for(i=0;i<amdt_layout_fragment_count(l);++i) {
        const amdt_fragment *f=amdt_layout_fragment(l,i);
        if(f->flags&AMDT_FRAGMENT_TAB) { CHECK(f->advance>0); ++tabs; }
    }
    for(i=0;i<amdt_layout_line_count(l);++i)
        if(amdt_get_node(a,amdt_layout_line(l,i)->block)->kind==AMDT_CODE_BLOCK) {
            if(amdt_layout_line(l,i)->flags&AMDT_LINE_CODE_HEADER) ++headers;
            else ++code_lines;
        }
    CHECK(tabs==2 && code_lines==2 && headers==1);
    CHECK(amdt_layout_line(l,2)->flags&AMDT_LINE_OVERFLOW);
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
static void syntax_colors_and_toggle(void)
{
    const char *code="int count = 42; // note\nchar *s = \"hello\";\n";
    char md[256],unknown[256];
    amdt_document *d,*u;
    amdt_cairo_page *p,*q;
    amdt_cairo_bitmap *colored_image,*plain=NULL,*fallback;
    amdt_cairo_render_options options={NULL,0};
    uint32_t w=360,h,x,y,purple=0,green=0,brown=0;
    size_t a,b;
    snprintf(md,sizeof(md),"~~~c\n%s~~~\n",code);
    snprintf(unknown,sizeof(unknown),"~~~unknown\n%s~~~\n",code);
    d=parse(md); u=parse(unknown); p=page(d,w); q=page(u,w);
    h=amdt_cairo_page_height(p);
    CHECK(h==amdt_cairo_page_height(q));
    colored_image=render(p,w,h,0,0); fallback=render(q,w,h,0,0);
    CHECK(amdt_cairo_render_ex(p,w,h,0,0,&options,&plain)==AMDT_OK && plain);
    {
        const unsigned char *pa=amdt_cairo_bitmap_data(plain,&a),*pb=amdt_cairo_bitmap_data(fallback,&b);
        /* Header labels intentionally differ; code body must match. */
        const amdt_line *header=amdt_layout_line(amdt_cairo_page_layout(p),0);
        uint32_t body=12+(header->ascent+header->descent)/64;
        CHECK(header->flags&AMDT_LINE_CODE_HEADER);
        CHECK(body<h && a==b && !memcmp(pa+a*body,pb+b*body,a*(h-body)));
    }
    for(y=40;y<h;++y) for(x=0;x<w;++x) {
        uint32_t c=pixel(colored_image,x,y),r=(c>>16)&255u,g=(c>>8)&255u,bl=c&255u;
        if(bl>r+30 && r>g+30) ++purple;
        if(g>r+35 && g>bl+15) ++green;
        if(r>g+40 && g>bl+15) ++brown;
    }
    CHECK(purple>10 && green>10 && brown>5);
    printf("  syntax-colored pixels: %u keyword, %u string, %u number\n",purple,green,brown);
    amdt_cairo_bitmap_free(colored_image); amdt_cairo_bitmap_free(fallback); amdt_cairo_bitmap_free(plain);
    amdt_cairo_page_free(p); amdt_cairo_page_free(q); amdt_free(d); amdt_free(u);
}
static void caret_selection_and_reflow(void)
{
    amdt_document *d=parse("office café á **negrito** texto comprido para reflow.");
    amdt_document *other=parse("office café á **negrito** texto comprido para reflow.");
    amdt_cairo_page *p=page(d,400),*narrow=page(d,100);
    const amdt_layout *l=amdt_cairo_page_layout(p);
    const amdt_fragment *first=amdt_layout_fragment(l,0),*second=NULL,*accent=NULL;
    const amdt_line *line=amdt_layout_line(l,0);
    amdt_caret a,b,c;
    amdt_selection range,foreign;
    amdt_cairo_render_options opt={&range,1};
    amdt_cairo_bitmap *selected=NULL,*plain,*small=NULL,*crop=NULL,*bad=NULL;
    uint32_t i,x,y,h=amdt_cairo_page_height(p),last=0,blue=0;
    char copy[128]; size_t len;
    CHECK(first && line && first->length==6);
    for(i=0;i<amdt_layout_fragment_count(l);++i) {
        const amdt_fragment *f=amdt_layout_fragment(l,i);
        if(f->node==first->node && f->offset==7) second=f;
        if(f->node==first->node && f->offset==13) accent=f;
    }
    CHECK(second && accent && accent->length==3);
    /* Sweep through 'office': monotone cluster boundaries and no caret
     * within the ffi ligature (DejaVu Sans). Compare scrolled hit mapping. */
    for(x=12;x<12+(first->advance+63)/64;++x) {
        CHECK(amdt_cairo_caret_at(p,(int32_t)x,15,0,0,&a)==AMDT_OK);
        CHECK(a.node==first->node && a.offset>=last && a.offset<=6);
        CHECK(a.offset!=2 && a.offset!=3); last=a.offset;
        CHECK(amdt_cairo_caret_at(p,(int32_t)x-5,13,5,2,&c)==AMDT_OK);
        CHECK(a.node==c.node && a.offset==c.offset);
    }
    for(x=12+(accent->x+63)/64;x<12+(accent->x+accent->advance)/64;++x) {
        CHECK(amdt_cairo_caret_at(p,(int32_t)x,15,0,0,&a)==AMDT_OK);
        CHECK(a.node==accent->node && (a.offset==13||a.offset==16));
    }
    /* Choose 'café' with carets snapped to exact visual edges. */
    CHECK(amdt_cairo_caret_at(p,12+(second->x+31)/64,15,0,0,&a)==AMDT_OK);
    CHECK(amdt_cairo_caret_at(p,12+(second->x+second->advance+31)/64,15,0,0,&b)==AMDT_OK);
    CHECK(a.offset==7 && b.offset==12);
    CHECK(amdt_selection_init(d,b,a,&range)==AMDT_OK);
    CHECK(amdt_selection_copy(d,&range,copy,sizeof(copy),&len)==AMDT_OK && len==5 && !strcmp(copy,"café"));
    CHECK(amdt_cairo_render_ex(p,400,h,0,0,&opt,&selected)==AMDT_OK);
    CHECK(amdt_cairo_render_ex(narrow,100,amdt_cairo_page_height(narrow),0,0,&opt,&small)==AMDT_OK);
    CHECK(amdt_cairo_render_ex(p,150,h,35,0,&opt,&crop)==AMDT_OK);
    plain=render(p,400,h,0,0);
    for(y=0;y<h;++y) for(x=0;x<400;++x) {
        uint32_t k=pixel(selected,x,y);
        if(k!=pixel(plain,x,y)) {
            CHECK(x>=12+second->x/64 && x<=12+(second->x+second->advance+63)/64);
            ++blue;
        }
    }
    CHECK(blue>100);
    {
        uint32_t tint=0;
        for(y=0;y<amdt_cairo_bitmap_height(small);++y)
            for(x=0;x<100;++x) {
                uint32_t k=pixel(small,x,y),r=(k>>16)&255u,g=(k>>8)&255u,bl=k&255u;
                if(r>=180 && r<=195 && g>=210 && g<=221 && bl>=245) ++tint;
            }
        CHECK(tint>50); /* selected pixels survived reflow */
    }
    for(y=0;y<h;++y) for(x=0;x<150;++x) CHECK(pixel(crop,x,y)==pixel(selected,x+35,y));
    CHECK(amdt_selection_init(other,a,b,&foreign)==AMDT_OK);
    opt.selection=&foreign;
    CHECK(amdt_cairo_render_ex(p,400,h,0,0,&opt,&bad)==AMDT_INVALID_ARGUMENT && !bad);
    printf("  selected %zu UTF-8 bytes; %u changed pixels; scroll/reflow retained range\n",len,blue);
    amdt_cairo_bitmap_free(selected); amdt_cairo_bitmap_free(plain); amdt_cairo_bitmap_free(small); amdt_cairo_bitmap_free(crop);
    amdt_cairo_page_free(p); amdt_cairo_page_free(narrow); amdt_free(d); amdt_free(other);
}
static void code_buttons_and_clicks(void)
{
    amdt_document *d=parse("~~~c\nint\tx = 42;\n~~~\n\n```python\n```\n");
    amdt_cairo_page *p=page(d,420),*tiny=page(d,5);
    const amdt_layout *l=amdt_cairo_page_layout(p);
    uint32_t h=amdt_cairo_page_height(p),i,count=0;
    amdt_cairo_bitmap *im=render(p,420,h,0,0);
    amdt_action a,b;
    size_t len;
    char out[64];
    for(i=0;i<amdt_layout_line_count(l);++i) {
        const amdt_line *line=amdt_layout_line(l,i);
        uint32_t x,y,u,v,ink=0;
        if(!(line->flags&AMDT_LINE_CODE_HEADER)) continue;
        CHECK(!line->fragment_count && line->action_width==34u*64);
        x=12+(line->x+line->width-line->action_width/2)/64;
        y=12+(line->y+line->ascent/2)/64;
        CHECK(amdt_cairo_action_at(p,420,h,x,y,0,0,&a)==AMDT_OK &&
              a.kind==AMDT_ACTION_COPY_CODE && a.node==line->block);
        CHECK(amdt_cairo_action_at(p,400,h,x-17,y-5,17,5,&b)==AMDT_OK &&
              b.kind==a.kind && b.node==a.node);
        a=amdt_action_click(a,b,0);
        CHECK(amdt_action_copy_code(d,a,out,sizeof(out),&len)==AMDT_OK);
        CHECK(count==0?!strcmp(out,"int\tx = 42;\n"):!len);
        CHECK(amdt_action_click(a,b,1).kind==AMDT_ACTION_NONE);
        CHECK(amdt_cairo_action_at(p,420,h,12,y,0,0,&b)==AMDT_OK && b.kind==AMDT_ACTION_NONE);
        CHECK(amdt_cairo_action_at(p,420,h,-1,y,0,0,&b)==AMDT_OK && b.kind==AMDT_ACTION_NONE);
        CHECK(amdt_cairo_action_at(p,420,h,420,y,0,0,&b)==AMDT_OK && b.kind==AMDT_ACTION_NONE);
        for(v=y-10;v<y+10;++v) for(u=x-12;u<x+12;++u) {
            uint32_t k=pixel(im,u,v);
            if(((k>>16)&255)<140 && ((k>>8)&255)<155 && (k&255)<170) ++ink;
        }
        CHECK(ink>18); /* actual icon outline, not just a hit region */
        ++count;
    }
    CHECK(count==2 && amdt_layout_width(amdt_cairo_page_layout(tiny))>=34u*64);
    printf("  %u copy buttons rendered and clicked, including empty code; scroll/margins checked\n",count);
    amdt_cairo_bitmap_free(im); amdt_cairo_page_free(tiny); amdt_cairo_page_free(p); amdt_free(d);
}
static void link_hit_and_navigation(void)
{
    amdt_document *d=parse("[Jump to destination](#destino) [web](https://example.org) [blocked](javascript:foo)\n\n"
                           "Lots of words to reflow the document a number of times in the narrow page. Lots of words.\n\n"
                           "| Column | Link |\n| --- | --- |\n| text | [documentation](guide.md) |\n\n"
                           "## Destino\n\nTarget text after heading.");
    amdt_cairo_page *p=page(d,420),*n=page(d,120);
    const amdt_layout *l=amdt_cairo_page_layout(p);
    uint32_t i,j,links=0,external=0,relative=0,blocked=0,h=amdt_cairo_page_height(p),anchor_y=0,narrow_y;
    amdt_navigation nav,destination={0};
    amdt_cairo_bitmap *full=render(p,420,h,0,0),*view;
    for(i=0;i<amdt_layout_line_count(l);++i) {
        const amdt_line *line=amdt_layout_line(l,i);
        for(j=0;j<line->fragment_count;++j) {
            const amdt_fragment *f=amdt_layout_fragment(l,line->first_fragment+j);
            amdt_action a,b;
            uint32_t x,y;
            if(f->link==AMDT_NONE || f->advance<128) continue;
            x=12+(f->x+f->advance/2)/64; y=12+(line->y+(line->ascent+line->descent)/2)/64;
            CHECK(amdt_cairo_action_at(p,420,h,x,y,0,0,&a)==AMDT_OK && a.kind==AMDT_ACTION_LINK && a.node==f->link);
            CHECK(amdt_cairo_action_at(p,420,h,x-5,y-5,5,5,&b)==AMDT_OK && b.node==a.node);
            CHECK(amdt_action_navigation(d,amdt_action_click(a,b,0),&nav)==AMDT_OK);
            if(nav.kind==AMDT_NAV_ANCHOR) destination=nav;
            else if(nav.kind==AMDT_NAV_EXTERNAL) ++external;
            else if(nav.kind==AMDT_NAV_RELATIVE) ++relative;
            else if(nav.kind==AMDT_NAV_BLOCKED) ++blocked;
            ++links;
        }
    }
    CHECK(links>=4 && destination.kind==AMDT_NAV_ANCHOR && external && relative && blocked);
    CHECK(amdt_cairo_anchor_scroll(p,&destination,&anchor_y) && anchor_y>30 && anchor_y<h);
    CHECK(amdt_cairo_anchor_scroll(n,&destination,&narrow_y) && narrow_y>anchor_y);
    view=render(p,420,h-anchor_y,0,anchor_y);
    for(i=0;i<h-anchor_y;++i) for(j=0;j<420;++j)
        CHECK(pixel(view,j,i)==pixel(full,j,i+anchor_y));
    printf("  %u link fragments clickable, anchor scroll %u -> %u after reflow\n",links,anchor_y,narrow_y);
    amdt_cairo_bitmap_free(full); amdt_cairo_bitmap_free(view); amdt_cairo_page_free(p); amdt_cairo_page_free(n); amdt_free(d);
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
    RUN(isolated_font_lifetime); RUN(syntax_colors_and_toggle); RUN(caret_selection_and_reflow); RUN(code_buttons_and_clicks); RUN(link_hit_and_navigation);
    host_fonts_free(&fonts);
    cairo_debug_reset_static_data(); /* process-local test cleanup only */
    printf("%u Cairo renderer test groups passed\n",groups);
    return 0;
}
