#include "../tools/host_fonts.h"
#include "amdt_viewer.h"
#include <cairo.h>
#include <time.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while (0)
#define RUN(f) do { f(); puts("PASS " #f); ++groups; } while (0)

static host_fonts fonts;
static const char *font_dir,*cjk_path,*indic_path;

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

static uint32_t viewer_node(const amdt_document *d,amdt_kind kind,const char *target)
{
    uint32_t i;
    for(i=0;i<amdt_node_count(d);++i) {
        const amdt_node *n=amdt_get_node(d,i);
        amdt_view v;
        if(n->kind!=kind) continue;
        if(!target) return i;
        v=amdt_string(d,n->target);
        if(v.length==strlen(target)&&!memcmp(v.data,target,v.length)) return i;
    }
    CHECK(0); return AMDT_NONE;
}
static amdt_viewer_state viewer_state(amdt_viewer *v)
{
    amdt_viewer_state s;
    CHECK(amdt_viewer_state_get(v,&s)==AMDT_OK);
    return s;
}
static void viewer_hit_point(amdt_viewer *v,uint32_t node,int32_t *x,int32_t *y)
{
    const amdt_layout *l=amdt_cairo_page_layout(amdt_viewer_page(v));
    amdt_viewer_state state=viewer_state(v);
    uint32_t padding=state.width/4<12?state.width/4:12,i,j;
    for(i=0;i<amdt_layout_line_count(l);++i) {
        const amdt_line *line=amdt_layout_line(l,i);
        if(line->block==node && (line->flags&AMDT_LINE_CODE_HEADER)) {
            *x=(int32_t)(padding+(line->x+line->width-line->action_width/2)/64)-(int32_t)state.scroll_x;
            *y=(int32_t)(padding+(line->y+line->ascent/2)/64)-(int32_t)state.scroll_y;
            return;
        }
        for(j=0;j<line->fragment_count;++j) {
            const amdt_fragment *f=amdt_layout_fragment(l,line->first_fragment+j);
            if(f->link!=node || f->advance<128) continue;
            *x=(int32_t)(padding+(f->x+f->advance/2)/64)-(int32_t)state.scroll_x;
            *y=(int32_t)(padding+(line->y+(line->ascent+line->descent)/2)/64)-(int32_t)state.scroll_y;
            return;
        }
    }
    CHECK(0);
}
static void viewer_pointer_history(void)
{
    const char *md="[Destination](#destino) [web](https://example.org) [bad](javascript:foo) [other](other.md) [missing](#missing)\n\n"
                   "A paragraph with many words and a long line that will wrap at narrow widths. Another long line.\n\n"
                   "## Destino\n\n[Top](#)\n\n"
                   "~~~c\nint\tx = 42;\n~~~\n\n"
                   "A long last paragraph with words for scrolling. More words.\n\n"
                   "## End\n\nOne more paragraph.\n";
    amdt_document *d=parse(md),*empty=parse("");
    amdt_viewer *v=NULL,*other=NULL;
    amdt_viewer_state s;
    amdt_viewer_event e;
    amdt_cairo_bitmap *im=NULL;
    amdt_navigation nav;
    uint32_t dest=viewer_node(d,AMDT_LINK,"#destino"),top=viewer_node(d,AMDT_LINK,"#"),
             code=viewer_node(d,AMDT_CODE_BLOCK,NULL),wide_y,narrow_y;
    int32_t x,y;
    char buffer[256],saved[256]; size_t len;
    const amdt_cairo_page *old;
    CHECK(amdt_viewer_create(d,&fonts.fonts,420,80,&v)==AMDT_OK);
    CHECK(amdt_viewer_create(empty,&fonts.fonts,420,80,&other)==AMDT_OK);
    CHECK(amdt_viewer_down(other,1,1)==AMDT_OK);
    CHECK(amdt_viewer_up(other,1,1,&e)==AMDT_OK && e.action.kind==AMDT_ACTION_NONE);
    CHECK(!amdt_viewer_selection(other) && !viewer_state(other).max_y);
    CHECK(!amdt_viewer_back(v) && !amdt_viewer_forward(v));
    viewer_hit_point(v,dest,&x,&y);
    CHECK(amdt_viewer_down(v,x,y)==AMDT_OK);
    CHECK(amdt_viewer_move(v,x+4,y)==AMDT_OK); /* exactly threshold */
    CHECK(amdt_viewer_move(v,x,y)==AMDT_OK);
    CHECK(amdt_viewer_up(v,x,y,&e)==AMDT_OK && e.action.kind==AMDT_ACTION_NONE);
    CHECK(!viewer_state(v).can_back && !viewer_state(v).scroll_y);
    /* Missed motion event is still a drag on release. */
    CHECK(amdt_viewer_down(v,x,y)==AMDT_OK);
    CHECK(amdt_viewer_up(v,x+20,y,&e)==AMDT_OK && e.action.kind==AMDT_ACTION_NONE);
    CHECK(amdt_viewer_selection(v) && amdt_viewer_copy_selection(v,NULL,0,&len)==AMDT_OK && len);
    CHECK(amdt_viewer_copy_selection(v,buffer,sizeof(buffer),&len)==AMDT_OK && len);
    memcpy(saved,buffer,len+1);
    CHECK(amdt_viewer_render(v,1,&im)==AMDT_OK && im);
    amdt_cairo_bitmap_free(im);
    /* Cancellation/release and geometry changes cannot activate a stale press. */
    CHECK(amdt_viewer_down(v,x,y)==AMDT_OK); amdt_viewer_cancel(v);
    CHECK(amdt_viewer_up(v,x,y,&e)==AMDT_OK && e.action.kind==AMDT_ACTION_NONE);
    CHECK(amdt_viewer_down(v,x,y)==AMDT_OK);
    old=amdt_viewer_page(v);
    CHECK(amdt_viewer_resize(v,420,90)==AMDT_OK && amdt_viewer_page(v)==old);
    CHECK(amdt_viewer_up(v,x,y,&e)==AMDT_OK && e.action.kind==AMDT_ACTION_NONE);
    CHECK(amdt_viewer_selection(v));
    /* Invalid resize leaves state and outstanding press intact. */
    CHECK(amdt_viewer_down(v,x,y)==AMDT_OK);
    CHECK(amdt_viewer_resize(v,4097,90)==AMDT_LIMIT && amdt_viewer_page(v)==old);
    CHECK(amdt_viewer_up(v,x,y,&e)==AMDT_OK && e.action.node==dest && e.navigation.kind==AMDT_NAV_ANCHOR);
    nav=e.navigation;
    s=viewer_state(v); wide_y=s.scroll_y;
    CHECK(wide_y>0 && s.can_back && !s.can_forward && amdt_viewer_selection(v));
    CHECK(amdt_viewer_resize(v,140,80)==AMDT_OK);
    CHECK(amdt_cairo_anchor_scroll(amdt_viewer_page(v),&nav,&narrow_y));
    s=viewer_state(v); CHECK(s.scroll_y==narrow_y && narrow_y>wide_y);
    CHECK(amdt_viewer_copy_selection(v,buffer,sizeof(buffer),&len)==AMDT_OK && len && !strcmp(buffer,saved));
    {
        amdt_cairo_bitmap *reference=NULL;
        amdt_cairo_render_options opt={amdt_viewer_selection(v),1};
        const unsigned char *a,*b; size_t sa,sb;
        CHECK(amdt_viewer_render(v,1,&im)==AMDT_OK);
        CHECK(amdt_cairo_render_ex(amdt_viewer_page(v),s.width,s.height,s.scroll_x,s.scroll_y,&opt,&reference)==AMDT_OK);
        a=amdt_cairo_bitmap_data(im,&sa); b=amdt_cairo_bitmap_data(reference,&sb);
        CHECK(sa==sb && !memcmp(a,b,sa*s.height));
        amdt_cairo_bitmap_free(im); amdt_cairo_bitmap_free(reference);
    }
    CHECK(amdt_viewer_back(v) && !viewer_state(v).scroll_y && viewer_state(v).can_forward);
    CHECK(amdt_viewer_forward(v) && viewer_state(v).scroll_y==narrow_y);
    CHECK(amdt_viewer_activate(v,top,&e)==AMDT_OK && !viewer_state(v).scroll_y);
    CHECK(amdt_viewer_back(v) && viewer_state(v).scroll_y==narrow_y);
    /* Distinct new navigation drops the forward entry, no OS opening. */
    CHECK(amdt_viewer_activate(v,viewer_node(d,AMDT_LINK,"https://example.org"),&e)==AMDT_OK &&
          e.navigation.kind==AMDT_NAV_EXTERNAL && viewer_state(v).can_forward);
    CHECK(amdt_viewer_activate(v,viewer_node(d,AMDT_LINK,"other.md"),&e)==AMDT_OK &&
          e.navigation.kind==AMDT_NAV_RELATIVE && viewer_state(v).scroll_y==narrow_y);
    CHECK(amdt_viewer_activate(v,viewer_node(d,AMDT_LINK,"javascript:foo"),&e)==AMDT_OK &&
          e.navigation.kind==AMDT_NAV_BLOCKED && viewer_state(v).can_forward);
    CHECK(amdt_viewer_activate(v,viewer_node(d,AMDT_LINK,"#missing"),&e)==AMDT_OK &&
          e.navigation.kind==AMDT_NAV_MISSING_ANCHOR && viewer_state(v).can_forward);
    CHECK(amdt_viewer_scroll(v,UINT32_MAX,UINT32_MAX)==AMDT_OK);
    s=viewer_state(v); CHECK(s.scroll_x==s.max_x && s.scroll_y==s.max_y);
    CHECK(amdt_viewer_activate(v,dest,&e)==AMDT_OK && !viewer_state(v).can_forward &&
          viewer_state(v).scroll_y==narrow_y);
    /* Locate the copy control and scroll it into the viewport. */
    CHECK(amdt_viewer_scroll(v,0,0)==AMDT_OK);
    viewer_hit_point(v,code,&x,&y);
    CHECK(y>15 && amdt_viewer_scroll(v,0,(uint32_t)y-15)==AMDT_OK);
    viewer_hit_point(v,code,&x,&y);
    CHECK(y>=0 && y<80 && x>=0 && x<140);
    CHECK(amdt_viewer_down(v,x,y)==AMDT_OK);
    CHECK(amdt_viewer_up(v,x,y,&e)==AMDT_OK && e.action.kind==AMDT_ACTION_COPY_CODE);
    CHECK(amdt_action_copy_code(d,e.action,buffer,sizeof(buffer),&len)==AMDT_OK && !strcmp(buffer,"int\tx = 42;\n"));
    CHECK(amdt_viewer_down(v,x,y)==AMDT_OK);
    CHECK(amdt_viewer_move(v,x-5,y)==AMDT_OK);
    CHECK(amdt_viewer_up(v,x,y,&e)==AMDT_OK && e.action.kind==AMDT_ACTION_NONE);
    CHECK(amdt_viewer_selection(v)); /* code button doesn't modify selection */
    CHECK(amdt_viewer_down(v,x,y)==AMDT_OK);
    CHECK(amdt_viewer_scroll(v,0,0)==AMDT_OK);
    CHECK(amdt_viewer_up(v,x,y,&e)==AMDT_OK && e.action.kind==AMDT_ACTION_NONE);
    CHECK(!viewer_state(other).scroll_y && !viewer_state(other).can_back);
    CHECK(amdt_viewer_selection_set(other,amdt_viewer_selection(v))==AMDT_INVALID_ARGUMENT);
    CHECK(amdt_viewer_down(v,13,15)==AMDT_OK);
    CHECK(amdt_viewer_move(v,INT32_MIN,INT32_MAX)==AMDT_OK);
    CHECK(amdt_viewer_up(v,INT32_MIN,INT32_MAX,&e)==AMDT_OK && e.action.kind==AMDT_ACTION_NONE);
    CHECK(amdt_viewer_selection_set(v,NULL)==AMDT_OK && !amdt_viewer_selection(v));
    CHECK(amdt_viewer_copy_selection(v,buffer,sizeof(buffer),&len)==AMDT_INVALID_ARGUMENT && !len);
    printf("  viewer anchor: %u -> %u px; gestures, copy and history isolated\n",wide_y,narrow_y);
    amdt_viewer_free(v); amdt_viewer_free(other); amdt_free(d); amdt_free(empty);
}
static void viewer_history_bounds_and_overflow(void)
{
    amdt_document *d=parse("[one](#one) [two](#two) [top](#)\n\n## One\n\n"
                           "~~~c\n0123456789012345678901234567890123456789012345678901234567890123456789\n~~~\n\n"
                           "## Two\n\nSome text\n");
    amdt_viewer *v=NULL;
    amdt_viewer_event e;
    uint32_t one=viewer_node(d,AMDT_LINK,"#one"),two=viewer_node(d,AMDT_LINK,"#two"),i;
    unsigned steps=0;
    amdt_viewer_state s;
    CHECK(amdt_viewer_create(d,&fonts.fonts,100,40,&v)==AMDT_OK);
    s=viewer_state(v);
    CHECK(s.max_x>100 && s.max_y>0);
    CHECK(amdt_cairo_page_width(amdt_viewer_page(v))==s.max_x+s.width);
    CHECK(amdt_viewer_scroll(v,UINT32_MAX,UINT32_MAX)==AMDT_OK);
    CHECK(viewer_state(v).scroll_x==s.max_x && viewer_state(v).scroll_y==s.max_y);
    for(i=0;i<AMDT_VIEWER_HISTORY_LIMIT+10;++i)
        CHECK(amdt_viewer_activate(v,i%2?one:two,&e)==AMDT_OK && e.navigation.kind==AMDT_NAV_ANCHOR);
    CHECK(amdt_viewer_activate(v,one,&e)==AMDT_OK); /* duplicate current */
    while(amdt_viewer_back(v)) ++steps;
    CHECK(steps==AMDT_VIEWER_HISTORY_LIMIT-1);
    steps=0; while(amdt_viewer_forward(v)) ++steps;
    CHECK(steps==AMDT_VIEWER_HISTORY_LIMIT-1);
    CHECK(amdt_viewer_back(v) && viewer_state(v).can_forward);
    CHECK(amdt_viewer_activate(v,viewer_node(d,AMDT_LINK,"#"),&e)==AMDT_OK &&
          !viewer_state(v).can_forward && !viewer_state(v).scroll_y);
    CHECK(amdt_viewer_resize(v,4096,4096)==AMDT_OK);
    s=viewer_state(v); CHECK(!s.scroll_x && !s.scroll_y && !s.max_x && !s.max_y);
    CHECK(amdt_viewer_back(v) && amdt_viewer_forward(v));
    CHECK(!viewer_state(v).scroll_y);
    CHECK(amdt_viewer_activate(v,AMDT_NONE,&e)==AMDT_INVALID_ARGUMENT && e.action.kind==AMDT_ACTION_NONE);
    printf("  bounded history: %u forward/back entries; horizontal overflow clamped\n",steps);
    amdt_viewer_free(v); amdt_free(d);
}


static void indexed_compare(const amdt_cairo_page *p,uint32_t w,uint32_t h,uint32_t x,uint32_t y,
                            const amdt_cairo_render_options *options,amdt_cairo_render_stats *indexed,
                            amdt_cairo_render_stats *reference)
{
    amdt_cairo_bitmap *a=NULL,*b=NULL;
    size_t sa,sb;
    const unsigned char *da,*db;
    CHECK(amdt_cairo_render_profiled(p,w,h,x,y,options,0,indexed,&a)==AMDT_OK);
    CHECK(amdt_cairo_render_profiled(p,w,h,x,y,options,1,reference,&b)==AMDT_OK);
    da=amdt_cairo_bitmap_data(a,&sa); db=amdt_cairo_bitmap_data(b,&sb);
    CHECK(sa==sb && !memcmp(da,db,sa*h));
    CHECK(!reference->indexed && reference->lines_drawn==reference->lines_total &&
          reference->lines_examined==reference->lines_total &&
          reference->fragments_drawn==reference->fragments_total &&
          reference->cells_drawn==reference->cells_total);
    amdt_cairo_bitmap_free(a); amdt_cairo_bitmap_free(b);
}
static void indexed_viewport_equivalence(void)
{
    static const char chunk[]="## seção — á́́́\n\n"
        "> Uma citação *itálica* e **AV** com [link](#). ~~riscado~~.\n\n"
        "- [x] ação office coração\n- item seguinte\n\n"
        "| Nome | Informação |\n| --- | --- |\n| á́́ | [guia](doc.md) |\n\n"
        "~~~c\nint x = 1234567890; /* comentário */\n"
        "01234567890123456789012345678901234567890123456789\n~~~\n\n---\n\n";
    unsigned k,tests=0;
    const unsigned count=128;
    char *md=malloc(count*(sizeof(chunk)-1)+1);
    amdt_document *d,*empty=parse("á");
    amdt_cairo_page *p,*small=page(empty,400),*narrow;
    amdt_cairo_render_stats indexed,reference,typical;
    amdt_selection range;
    amdt_caret start={AMDT_NONE,0},finish={AMDT_NONE,0};
    amdt_cairo_render_options opt={&range,1};
    uint32_t h,i,table_y=0,code_y=0,accent_y=0;
    const amdt_layout *layout;
    clock_t a,b,prep;
    CHECK(md && !amdt_cairo_page_prepare_viewport(NULL));
    CHECK(!amdt_cairo_page_prepare_viewport(small));
    indexed_compare(small,400,50,0,0,NULL,&indexed,&reference);
    CHECK(!indexed.indexed);
    for(k=0;k<count;++k) memcpy(md+k*(sizeof(chunk)-1),chunk,sizeof(chunk)-1);
    md[count*(sizeof(chunk)-1)]=0;
    d=parse(md); free(md); p=page(d,400);
    for(i=0;i<amdt_node_count(d);++i) {
        const amdt_node *n=amdt_get_node(d,i);
        if(n->kind==AMDT_TEXT && n->text.length) {
            if(start.node==AMDT_NONE) start.node=i;
            finish.node=i; finish.offset=n->text.length;
        }
    }
    CHECK(amdt_selection_init(d,start,finish,&range)==AMDT_OK);
    layout=amdt_cairo_page_layout(p); h=amdt_cairo_page_height(p);
    CHECK(amdt_layout_line_count(layout)>1000);
    for(i=0;i<amdt_layout_line_count(layout);++i) {
        const amdt_line *l=amdt_layout_line(layout,i);
        if(l->y/64<h/2) continue;
        if(!table_y && (l->flags&AMDT_LINE_TABLE)) table_y=12+l->y/64;
        if(!code_y && (l->flags&AMDT_LINE_CODE_HEADER)) code_y=12+l->y/64;
        if(!accent_y && amdt_get_node(d,l->block)->kind==AMDT_HEADING) accent_y=12+l->y/64;
        if(table_y && code_y && accent_y) break;
    }
    CHECK(table_y && code_y && accent_y);
    a=clock();
#if defined(CAIRO_HAS_RECORDING_SURFACE) && CAIRO_HAS_RECORDING_SURFACE && !defined(AMDT_DISABLE_INK_INDEX)
    CHECK(amdt_cairo_page_prepare_viewport(p) && amdt_cairo_page_prepare_viewport(p));
#else
    CHECK(!amdt_cairo_page_prepare_viewport(p));
#endif
    prep=clock()-a;
    indexed_compare(p,400,120,0,h/2,&opt,&typical,&reference);
    ++tests;
    for(k=0;k<9;++k) {
        uint32_t ys[]={0,1,h/3,h-30,h+20,table_y-1,code_y+10,accent_y-1,accent_y+1};
        opt.syntax_highlight=(int)(k%2);
        indexed_compare(p,180,k>=7?1:90,k%2?20:0,ys[k],k%3?&opt:NULL,&indexed,&reference);
        ++tests;
#if defined(CAIRO_HAS_RECORDING_SURFACE) && CAIRO_HAS_RECORDING_SURFACE && !defined(AMDT_DISABLE_INK_INDEX)
        CHECK(indexed.indexed && indexed.lines_examined<reference.lines_total/8 &&
              indexed.lines_drawn<reference.lines_total/8 &&
              indexed.fragments_drawn<reference.fragments_total/8);
        if(k==4) CHECK(!indexed.lines_drawn && !indexed.cells_drawn);
#endif
    }
    /* New page after reflow has its own index and cell/band geometry. */
    narrow=page(d,155);
    (void)amdt_cairo_page_prepare_viewport(narrow);
    indexed_compare(narrow,120,105,50,amdt_cairo_page_height(narrow)/2,&opt,&indexed,&reference);
    ++tests;
    /* Timing is diagnostic only; no wall/CPU threshold in CI. */
    a=clock();
    for(k=0;k<6;++k) {
        amdt_cairo_bitmap *b1=NULL;
        CHECK(amdt_cairo_render_profiled(p,400,120,0,h/2+15*k,NULL,1,NULL,&b1)==AMDT_OK);
        amdt_cairo_bitmap_free(b1);
    }
    b=clock()-a; a=clock();
    for(k=0;k<6;++k) {
        amdt_cairo_bitmap *b1=NULL;
        CHECK(amdt_cairo_render(p,400,120,0,h/2+15*k,&b1)==AMDT_OK);
        amdt_cairo_bitmap_free(b1);
    }
    a=clock()-a;
    printf("  %u indexed/reference viewports byte-identical; typical %u/%u lines, %u/%u fragments, %u/%u cells; prep %.3fs, 6 full %.3fs vs viewport %.3fs\n",
           tests,typical.lines_drawn,typical.lines_total,typical.fragments_drawn,typical.fragments_total,
           typical.cells_drawn,typical.cells_total,(double)prep/CLOCKS_PER_SEC,
           (double)b/CLOCKS_PER_SEC,(double)a/CLOCKS_PER_SEC);
    amdt_cairo_page_free(narrow); amdt_cairo_page_free(p); amdt_cairo_page_free(small);
    amdt_free(d); amdt_free(empty);
}


static amdt_cairo_font *fixture_font(const char *path,uint32_t size)
{
    amdt_cairo_font *font=NULL;
    unsigned char *bytes=NULL; size_t n;
    CHECK(read_bytes(path,64u*1024u*1024u,&bytes,&n)==AMDT_OK);
    CHECK(amdt_cairo_font_create(bytes,n,0,size,&font)==AMDT_OK && font);
    free(bytes); return font;
}
static void unicode_fallback_spans(void)
{
    static const char text[]="office 漢字 क्षि ação";
    amdt_document *d=parse(text),*han=parse("漢字"),*indic=parse("क्षि"),
                  *rtl=parse("سلام"),*mixed=parse("a漢"),*missing=parse("\xf4\x8f\xbf\xbf");
    amdt_cairo_font *cjk=fixture_font(cjk_path,20),*dev=fixture_font(indic_path,20);
    amdt_cairo_fonts portfolio=fonts.fonts,only={0};
    amdt_cairo_page *p=NULL,*q=NULL,*r=NULL,*bad=NULL;
    const amdt_layout *l;
    const amdt_fragment *cf=NULL,*clast=NULL,*df=NULL,*lf=NULL;
    amdt_caret a,b;
    const amdt_line *line;
    amdt_selection range;
    amdt_cairo_bitmap *im;
    amdt_cairo_render_options opt={&range,1};
    uint32_t i,x,j,h,cjk_advance=0;
    char buffer[64]; size_t length;
    CHECK(amdt_cairo_page_build(d,&fonts.fonts,400,&bad)!=AMDT_OK && !bad);
    portfolio.fallbacks[0]=cjk; portfolio.fallbacks[1]=dev;
    CHECK(amdt_cairo_page_build(d,&portfolio,400,&p)==AMDT_OK);
    l=amdt_cairo_page_layout(p); line=amdt_layout_line(l,0);
    CHECK(amdt_layout_line_count(l)==1);
    for(i=0;i<amdt_layout_fragment_count(l);++i) {
        const amdt_fragment *f=amdt_layout_fragment(l,i);
        if(f->flags&AMDT_FRAGMENT_SPACE) continue;
        if(f->offset==0) lf=f;
        if(f->offset>=7 && f->offset<13) {
            if(!cf) cf=f;
            clast=f; cjk_advance+=f->advance;
        }
        if(f->offset==14) df=f;
    }
    CHECK(lf && cf && clast && df && cf->offset==7 && clast->offset+clast->length==13 && df->length==strlen("क्षि"));
    only.regular=cjk;
    CHECK(amdt_cairo_page_build(han,&only,400,&q)==AMDT_OK);
    { const amdt_layout *ref=amdt_cairo_page_layout(q);
      uint32_t sum=0;
      for(i=0;i<amdt_layout_fragment_count(ref);++i) {
          const amdt_fragment *f=amdt_layout_fragment(ref,i);
          CHECK(cf->ascent==f->ascent && cf->descent==f->descent);
          sum+=f->advance;
      }
      CHECK(cjk_advance==sum); }
    amdt_cairo_page_free(q); q=NULL; only.regular=dev;
    CHECK(amdt_cairo_page_build(indic,&only,400,&q)==AMDT_OK);
    { const amdt_fragment *f=amdt_layout_fragment(amdt_cairo_page_layout(q),0);
      CHECK(df->advance==f->advance && df->ascent==f->ascent && df->descent==f->descent); }
    CHECK(amdt_cairo_page_build(d,&portfolio,95,&r)==AMDT_OK &&
          amdt_layout_line_count(amdt_cairo_page_layout(r))>1);
    h=amdt_cairo_page_height(p); im=render(p,400,h,0,0);
    CHECK(colored(im,12+cf->x/64,12+line->y/64,12+(cf->x+cjk_advance+63)/64,h-12)>25);
    CHECK(colored(im,12+df->x/64,12+line->y/64,12+(df->x+df->advance+63)/64,h-12)>25);
    amdt_cairo_bitmap_free(im);
    /* A full conjunct is one indivisible cluster, even on fallback face. */
    for(x=12+(df->x+63)/64;x<12+(df->x+df->advance)/64;++x) {
        CHECK(amdt_cairo_caret_at(p,x,12+line->y/64+2,0,0,&a)==AMDT_OK);
        CHECK(a.node==df->node && (a.offset==df->offset || a.offset==df->offset+df->length));
    }
    a=(amdt_caret){cf->node,cf->offset}; b=(amdt_caret){df->node,df->offset+df->length};
    CHECK(amdt_selection_init(d,a,b,&range)==AMDT_OK);
    CHECK(amdt_selection_copy(d,&range,buffer,sizeof(buffer),&length)==AMDT_OK &&
          !strcmp(buffer,"漢字 क्षि"));
    CHECK(amdt_cairo_render_ex(r,95,amdt_cairo_page_height(r),0,0,&opt,&im)==AMDT_OK);
    amdt_cairo_bitmap_free(im);
    /* A longer fallback document also exercises culling and viewer reflow. */
    {
        char many[40*(sizeof(text)+1)+1];
        const size_t row=sizeof(text)+1;
        amdt_document *longdoc;
        amdt_cairo_page *longpage=NULL;
        amdt_cairo_render_stats is,rs;
        amdt_viewer *viewer=NULL;
        for(j=0;j<40;++j) {
            memcpy(many+j*row,text,sizeof(text)-1);
            memcpy(many+j*row+sizeof(text)-1,"\n\n",2);
        }
        many[40*row]=0; longdoc=parse(many);
        CHECK(amdt_cairo_page_build(longdoc,&portfolio,220,&longpage)==AMDT_OK);
        (void)amdt_cairo_page_prepare_viewport(longpage);
        indexed_compare(longpage,180,70,0,amdt_cairo_page_height(longpage)/2,NULL,&is,&rs);
        CHECK(amdt_viewer_create(longdoc,&portfolio,220,70,&viewer)==AMDT_OK);
        CHECK(amdt_viewer_scroll(viewer,0,80)==AMDT_OK && amdt_viewer_resize(viewer,95,70)==AMDT_OK);
        CHECK(amdt_viewer_render(viewer,1,&im)==AMDT_OK);
        amdt_cairo_bitmap_free(im); amdt_viewer_free(viewer);
        amdt_cairo_page_free(longpage); amdt_free(longdoc);
    }
    for(j=0;j<3;++j) {
        const amdt_document *reject[]={rtl,mixed,missing};
        if(j==1 && amdt_cairo_unicode_breaks_available()) {
            CHECK(amdt_cairo_page_build(reject[j],&portfolio,400,&bad)==AMDT_OK && bad);
            amdt_cairo_page_free(bad); bad=NULL;
        } else CHECK(amdt_cairo_page_build(reject[j],&portfolio,400,&bad)!=AMDT_OK && !bad);
    }
    printf("  explicit fallback: CJK advance %u, Indic advance %u (1/64 px), %zu copied bytes, %u narrow lines\n",
           cjk_advance,df->advance,length,amdt_layout_line_count(amdt_cairo_page_layout(r)));
    amdt_cairo_page_free(r); amdt_cairo_page_free(q); amdt_cairo_page_free(p);
    amdt_cairo_font_free(cjk); amdt_cairo_font_free(dev);
    amdt_free(d); amdt_free(han); amdt_free(indic); amdt_free(rtl); amdt_free(mixed); amdt_free(missing);
}


static void cjk_wrap_profile(void)
{
    static const char text[]="漢字（中文）。漢字漢字";
    amdt_document *d=parse("[漢字（中文）。漢字漢字](#)"),*code=parse("~~~\n漢字（中文）。漢字漢字\n~~~"),
                  *var=parse("漢\xef\xb8\x80字漢字");
    amdt_cairo_font *cjk=fixture_font(cjk_path,20);
    amdt_cairo_fonts portfolio=fonts.fonts;
    amdt_cairo_page *wide=NULL,*narrow=NULL,*cp=NULL,*vp=NULL;
    const amdt_layout *l;
    amdt_cairo_bitmap *im;
    amdt_selection selection;
    amdt_caret a={AMDT_NONE,0},b={AMDT_NONE,0};
    uint32_t i,j,source=0,lines;
    char copy[128]; size_t len;
    portfolio.fallbacks[0]=cjk;
    CHECK(amdt_cairo_page_build(d,&portfolio,400,&wide)==AMDT_OK);
    CHECK(amdt_cairo_page_build(d,&portfolio,110,&narrow)==AMDT_OK);
    l=amdt_cairo_page_layout(narrow);
    lines=amdt_layout_line_count(l);
    CHECK(amdt_layout_line_count(amdt_cairo_page_layout(wide))==1);
    if(!amdt_cairo_unicode_breaks_available()) {
        CHECK(lines==1 && amdt_layout_line(l,0)->flags&AMDT_LINE_OVERFLOW);
        puts("  Unicode break adapter disabled: legacy CJK overflow retained");
    } else {
        CHECK(lines>=3 && amdt_layout_width(l)<=86u*64u);
        for(i=0;i<lines;++i) {
            const amdt_line *line=amdt_layout_line(l,i);
            CHECK(line->fragment_count && !(line->flags&AMDT_LINE_OVERFLOW));
            for(j=0;j<line->fragment_count;++j) {
                const amdt_fragment *f=amdt_layout_fragment(l,line->first_fragment+j);
                amdt_action action;
                const char *s=text+source;
                CHECK(f->link!=AMDT_NONE && f->offset==source && f->length);
                if(!j) CHECK(strncmp(s,"）",3)&&strncmp(s,"。",3));
                if(j+1==line->fragment_count) CHECK(f->length>=3 && strncmp(s+f->length-3,"（",3));
                if(a.node==AMDT_NONE) a=(amdt_caret){f->node,f->offset};
                source+=f->length; b=(amdt_caret){f->node,source};
                CHECK(amdt_cairo_action_at(narrow,110,amdt_cairo_page_height(narrow),
                     12+(f->x+f->advance/2)/64,12+(line->y+line->ascent/2)/64,0,0,&action)==AMDT_OK &&
                     action.kind==AMDT_ACTION_LINK && action.node==f->link);
            }
        }
        CHECK(source==strlen(text));
        CHECK(amdt_selection_init(d,a,b,&selection)==AMDT_OK);
        CHECK(amdt_selection_copy(d,&selection,copy,sizeof(copy),&len)==AMDT_OK && !strcmp(copy,text));
        CHECK(amdt_cairo_render_ex(narrow,110,amdt_cairo_page_height(narrow),0,0,
              &(amdt_cairo_render_options){&selection,1},&im)==AMDT_OK);
        CHECK(colored(im,0,0,110,amdt_cairo_page_height(narrow))>100);
        amdt_cairo_bitmap_free(im);
        CHECK(amdt_cairo_page_build(var,&portfolio,45,&vp)==AMDT_OK);
        l=amdt_cairo_page_layout(vp);
        CHECK(amdt_layout_fragment(l,0)->length>=6); /* Han + VS together */
        for(i=0;i<amdt_layout_fragment_count(l);++i)
            CHECK(amdt_layout_fragment(l,i)->offset!=3);
        printf("  CJK link reflows 1 -> %u lines, %zu exact copied bytes; punctuation and VS retained\n",lines,len);
        {
            const char *const kana[]={"かきくけこさしすせそ","カキクケコサシスセソ"};
            for(j=0;j<2;++j) {
                amdt_document *kd=parse(kana[j]);
                amdt_cairo_page *kp=NULL;
                CHECK(amdt_cairo_page_build(kd,&portfolio,110,&kp)==AMDT_OK);
                CHECK(amdt_layout_line_count(amdt_cairo_page_layout(kp))>1 &&
                      amdt_layout_width(amdt_cairo_page_layout(kp))<=86u*64u);
                amdt_cairo_page_free(kp); amdt_free(kd);
            }
        }
    }
    CHECK(amdt_cairo_page_build(code,&portfolio,110,&cp)==AMDT_OK);
    l=amdt_cairo_page_layout(cp);
    CHECK(amdt_layout_line_count(l)==2 && (amdt_layout_line(l,1)->flags&AMDT_LINE_OVERFLOW));
    amdt_cairo_page_free(vp); amdt_cairo_page_free(cp); amdt_cairo_page_free(narrow); amdt_cairo_page_free(wide);
    amdt_cairo_font_free(cjk); amdt_free(d); amdt_free(code); amdt_free(var);
}

/* A non-CJK mixed word must be a single measured fragment even though
 * its glyphs use multiple faces. Compare to the same text manually split
 * at script boundaries with emphasis selecting the exact same primary
 * font. This exercises real pixels, not just success and byte counts. */
static void mixed_ltr_render(void)
{
    static const char text[]="officeक्षिБΩé";
    amdt_document *d=parse(text),*ref=parse("office*क्षि*Б*Ω*é");
    amdt_cairo_fonts portfolio=fonts.fonts;
    amdt_cairo_font *dev=fixture_font(indic_path,20);
    amdt_cairo_page *p=NULL,*q=NULL;
    amdt_cairo_bitmap *a,*b,*selected;
    const amdt_layout *l;
    const amdt_fragment *f;
    amdt_selection selection;
    amdt_caret caret;
    uint32_t x,last=0,h,seen=0,i;
    size_t sa,sb,length;
    char copy[64];
    portfolio.fallbacks[0]=dev; portfolio.italic=portfolio.regular;
    if(!amdt_cairo_unicode_breaks_available()) {
        CHECK(amdt_cairo_page_build(d,&portfolio,400,&p)!=AMDT_OK && !p);
        goto done;
    }
    CHECK(amdt_cairo_page_build(d,&fonts.fonts,400,&p)!=AMDT_OK && !p); /* no Indic face */
    CHECK(amdt_cairo_page_build(d,&portfolio,400,&p)==AMDT_OK);
    CHECK(amdt_cairo_page_build(ref,&portfolio,400,&q)==AMDT_OK);
    l=amdt_cairo_page_layout(p);
    CHECK(amdt_layout_fragment_count(l)==1 && amdt_layout_line_count(l)==1);
    f=amdt_layout_fragment(l,0);
    CHECK(f->length==strlen(text) && f->offset==0);
    CHECK(amdt_layout_fragment_count(amdt_cairo_page_layout(q))==5);
    CHECK(amdt_layout_width(l)==amdt_layout_width(amdt_cairo_page_layout(q)));
    h=amdt_cairo_page_height(p);
    CHECK(h==amdt_cairo_page_height(q));
    a=render(p,400,h,0,0); b=render(q,400,h,0,0);
    {
        const unsigned char *pa=amdt_cairo_bitmap_data(a,&sa),*pb=amdt_cairo_bitmap_data(b,&sb);
        CHECK(sa==sb && !memcmp(pa,pb,sa*h));
    }
    for(x=12;x<=12+(f->advance+63)/64;++x) {
        CHECK(amdt_cairo_caret_at(p,x,14,0,0,&caret)==AMDT_OK);
        CHECK(caret.node==f->node && caret.offset>=last);
        CHECK(caret.offset<=6 || caret.offset==6+strlen("क्षि") ||
              caret.offset==6+strlen("क्षिБ") || caret.offset==6+strlen("क्षिБΩ") ||
              caret.offset==strlen(text)); /* never inside Indic conjunct or decomposed accent */
        if(caret.offset==6) seen|=1u;
        if(caret.offset==6+strlen("क्षि")) seen|=2u;
        if(caret.offset==6+strlen("क्षिБ")) seen|=4u;
        if(caret.offset==6+strlen("क्षिБΩ")) seen|=8u;
        last=caret.offset;
    }
    CHECK(seen==15 && last==strlen(text));
    CHECK(amdt_selection_init(d,(amdt_caret){f->node,6},
          (amdt_caret){f->node,6+(uint32_t)strlen("क्षि")},&selection)==AMDT_OK);
    CHECK(amdt_selection_copy(d,&selection,copy,sizeof(copy),&length)==AMDT_OK &&
          !strcmp(copy,"क्षि"));
    CHECK(amdt_cairo_render_ex(p,400,h,0,0,&(amdt_cairo_render_options){&selection,1},&selected)==AMDT_OK);
    {
        const unsigned char *pa=amdt_cairo_bitmap_data(a,&sa),*pb=amdt_cairo_bitmap_data(selected,&sb);
        CHECK(sa==sb && memcmp(pa,pb,sa*h));
    }
    amdt_cairo_bitmap_free(selected); amdt_cairo_bitmap_free(b); amdt_cairo_bitmap_free(a);
    {
        const char *const rejected[]={"aسلام","aאב","a؛漢","a\xe2\x80\x8f漢","a😀漢"};
        for(i=0;i<sizeof(rejected)/sizeof(rejected[0]);++i) {
            amdt_document *bad=parse(rejected[i]); amdt_cairo_page *bp=NULL;
            CHECK(amdt_cairo_page_build(bad,&portfolio,400,&bp)!=AMDT_OK && !bp);
            amdt_free(bad);
        }
    }
    printf("  mixed Latin/Indic/Cyrillic/Greek word: %zu bytes, exact %u x %u reference pixels; conjunct/caret preserved\n",
           strlen(text),400u,h);
done:
    amdt_cairo_page_free(q); amdt_cairo_page_free(p);
    amdt_cairo_font_free(dev); amdt_free(ref); amdt_free(d);
}

static void mixed_ltr_wrap(void)
{
    static const char text[]="AROS漢字かなカナ漢字かなカナ";
    amdt_document *d=parse("[AROS漢字かなカナ漢字かなカナ](#)"),
                  *code=parse("~~~\nAROS漢字かなカナ漢字かなカナ\n~~~");
    amdt_cairo_font *cjk=fixture_font(cjk_path,20);
    amdt_cairo_fonts portfolio=fonts.fonts;
    amdt_cairo_page *wide=NULL,*narrow=NULL,*cp=NULL;
    amdt_cairo_bitmap *im,*cm;
    const amdt_layout *l,*wl,*cl;
    amdt_caret a={AMDT_NONE,0},b={AMDT_NONE,0};
    amdt_selection selection;
    uint32_t i,j,offset=0,total=0,wtotal=0,lines;
    size_t length;
    char copy[128];
    portfolio.fallbacks[0]=cjk;
    if(!amdt_cairo_unicode_breaks_available()) {
        CHECK(amdt_cairo_page_build(d,&portfolio,400,&wide)!=AMDT_OK && !wide);
        goto done;
    }
    CHECK(amdt_cairo_page_build(d,&portfolio,400,&wide)==AMDT_OK);
    CHECK(amdt_cairo_page_build(d,&portfolio,110,&narrow)==AMDT_OK);
    wl=amdt_cairo_page_layout(wide); l=amdt_cairo_page_layout(narrow);
    lines=amdt_layout_line_count(l);
    CHECK(amdt_layout_line_count(wl)==1 && lines>1 && amdt_layout_width(l)<=86u*64u);
    for(i=0;i<amdt_layout_fragment_count(wl);++i)
        wtotal+=amdt_layout_fragment(wl,i)->advance;
    for(i=0;i<lines;++i) {
        const amdt_line *line=amdt_layout_line(l,i);
        CHECK(line->fragment_count && !(line->flags&AMDT_LINE_OVERFLOW));
        for(j=0;j<line->fragment_count;++j) {
            const amdt_fragment *f=amdt_layout_fragment(l,line->first_fragment+j);
            amdt_action action;
            CHECK(f->offset==offset && f->length && f->link!=AMDT_NONE);
            if(a.node==AMDT_NONE) a=(amdt_caret){f->node,0};
            total+=f->advance; offset+=f->length; b=(amdt_caret){f->node,offset};
            CHECK(amdt_cairo_action_at(narrow,110,amdt_cairo_page_height(narrow),
                12+(f->x+f->advance/2)/64,12+(line->y+line->ascent/2)/64,0,0,&action)==AMDT_OK &&
                action.kind==AMDT_ACTION_LINK && action.node==f->link);
        }
    }
    CHECK(offset==strlen(text) && total==wtotal);
    CHECK(amdt_selection_init(d,a,b,&selection)==AMDT_OK);
    CHECK(amdt_selection_copy(d,&selection,copy,sizeof(copy),&length)==AMDT_OK && !strcmp(copy,text));
    CHECK(amdt_cairo_render_ex(narrow,110,amdt_cairo_page_height(narrow),0,0,
          &(amdt_cairo_render_options){&selection,1},&im)==AMDT_OK);
    CHECK(colored(im,0,0,110,amdt_cairo_page_height(narrow))>100);
    amdt_cairo_bitmap_free(im);
    /* Whole code word has mixed glyph faces but remains unwrapped.
     * Copy action retains the original UTF-8 and terminal newline. */
    CHECK(amdt_cairo_page_build(code,&portfolio,110,&cp)==AMDT_OK);
    cl=amdt_cairo_page_layout(cp);
    CHECK(amdt_layout_line_count(cl)==2 && (amdt_layout_line(cl,1)->flags&AMDT_LINE_OVERFLOW));
    CHECK(amdt_layout_line(cl,1)->fragment_count==1);
    CHECK(amdt_code_copy(code,amdt_layout_line(cl,1)->block,copy,sizeof(copy),&length)==AMDT_OK &&
          length==strlen(text)+1 && !memcmp(copy,text,strlen(text)) && copy[length-1]=='\n');
    cm=render(cp,110,amdt_cairo_page_height(cp),60,0);
    CHECK(colored(cm,0,0,110,amdt_cairo_page_height(cp))>100); amdt_cairo_bitmap_free(cm);
    printf("  mixed Latin/Han/kana link: 1 -> %u lines, %zu copied bytes, code still overflows\n",lines,strlen(text));
done:
    amdt_cairo_page_free(cp); amdt_cairo_page_free(narrow); amdt_cairo_page_free(wide);
    amdt_cairo_font_free(cjk); amdt_free(code); amdt_free(d);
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
    if(argc!=4) { fprintf(stderr,"usage: %s dejavu-font-dir NotoSansCJK.ttc NotoSansDevanagari.ttf\n",argv[0]); return 2; }
    font_dir=argv[1]; cjk_path=argv[2]; indic_path=argv[3]; CHECK(host_fonts_load(font_dir,&fonts)==AMDT_OK);
    RUN(empty_and_bounds); RUN(actual_pixels); RUN(deterministic_crop_and_scroll);
    RUN(width_reflow_and_lifetime); RUN(table_pixels_and_horizontal_scroll); RUN(fenced_code_pixels_and_tabs); RUN(font_and_profile_failures);
    RUN(isolated_font_lifetime); RUN(syntax_colors_and_toggle); RUN(caret_selection_and_reflow); RUN(code_buttons_and_clicks); RUN(link_hit_and_navigation); RUN(viewer_pointer_history); RUN(viewer_history_bounds_and_overflow); RUN(indexed_viewport_equivalence); RUN(unicode_fallback_spans); RUN(cjk_wrap_profile); RUN(mixed_ltr_render); RUN(mixed_ltr_wrap);
    host_fonts_free(&fonts);
    cairo_debug_reset_static_data(); /* process-local test cleanup only */
    printf("%u Cairo renderer test groups passed\n",groups);
    return 0;
}
