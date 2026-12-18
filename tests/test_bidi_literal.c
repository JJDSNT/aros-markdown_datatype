#include "amdt_cairo_bidi_page.h"
#include "../tools/host_fonts.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if(!(x)) { fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while(0)
#define OK(x) do { amdt_status s_=(x); if(s_!=AMDT_OK) { fprintf(stderr,"%s:%d: %s: %s\n",__FILE__,__LINE__,#x,amdt_status_name(s_)); exit(1); } } while(0)
#define RUN(f) do { f(); puts("PASS " #f); groups++; } while(0)
static host_fonts fonts;
static const char *png_path;
static amdt_document *parse(const char *md)
{
    amdt_document *d=NULL; amdt_options o;
    amdt_options_init(&o); o.gfm=1; OK(amdt_parse(md,strlen(md),&o,&d)); return d;
}
static amdt_cairo_bidi_page *page(const amdt_document *d,uint32_t width)
{
    amdt_cairo_bidi_page *p=NULL; OK(amdt_cairo_bidi_page_build(d,&fonts.fonts,width,NULL,&p)); return p;
}
static uint32_t pixel(const amdt_cairo_bitmap *b,uint32_t x,uint32_t y)
{ uint32_t v; OK(amdt_cairo_bitmap_pixel(b,x,y,&v)); return v; }
static amdt_bidi_page_position find(const amdt_cairo_bidi_page *p,uint32_t node,uint32_t offset,amdt_display_affinity a)
{
    amdt_bidi_page_position pos; amdt_caret caret;
    OK(amdt_cairo_bidi_page_find_semantic(p,(amdt_caret){node,offset},a,&pos));
    OK(amdt_cairo_bidi_page_semantic(p,pos,&caret));
    CHECK(caret.node==node && caret.offset==offset); return pos;
}
static amdt_action copy_hit(const amdt_cairo_bidi_page *p,const amdt_bidi_page_box *b)
{
    const amdt_line *header=amdt_layout_line(b->literal,0);
    uint32_t x,y,sx,sy; amdt_action a;
    CHECK(header && (header->flags&AMDT_LINE_CODE_HEADER));
    x=b->x+(header->x+header->width-header->action_width/2)/64;
    y=b->y+(header->y+header->ascent/2)/64;
    sx=x>10?x-10:0; sy=y>10?y-10:0;
    a=amdt_cairo_bidi_page_action_at(p,32,32,(int32_t)(x-sx),(int32_t)(y-sy),sx,sy);
    CHECK(a.node==b->block && a.kind==AMDT_ACTION_COPY_CODE);
    CHECK(amdt_cairo_bidi_page_action_at(p,1,1,10,10,sx,sy).kind==AMDT_ACTION_NONE);
    CHECK(amdt_cairo_bidi_page_action_at(p,32,32,0,0,b->x,b->y).kind!=AMDT_ACTION_COPY_CODE);
    CHECK(amdt_action_click(a,a,1).kind==AMDT_ACTION_NONE && amdt_action_click(a,a,0).kind==AMDT_ACTION_COPY_CODE);
    return a;
}
static void compare_legacy(const amdt_document *d,const amdt_cairo_bidi_page *p,uint32_t width)
{
    amdt_cairo_page *legacy=NULL; amdt_cairo_bitmap *a=NULL,*b=NULL;
    uint32_t x,y,extent=amdt_cairo_bidi_page_width(p);
    const amdt_bidi_page_box *box=amdt_cairo_bidi_page_box(p,0);
    OK(amdt_cairo_page_build(d,&fonts.fonts,width,&legacy));
    CHECK(amdt_cairo_page_width(legacy)==extent);
    OK(amdt_cairo_render(legacy,extent,box->y+box->height,0,0,&a));
    OK(amdt_cairo_bidi_page_render(p,extent,box->y+box->height,0,0,NULL,NULL,&b));
    for(y=0;y<box->y+box->height;y++) for(x=0;x<extent;x++) CHECK(pixel(a,x,y)==pixel(b,x,y));
    printf("  legacy vs composed literal: %ux%u exact pixels\n",extent,box->y+box->height);
    amdt_cairo_bitmap_free(a); amdt_cairo_bitmap_free(b); amdt_cairo_page_free(legacy);
}
static void fences_and_copy_controls(void)
{
    const char *code="int main(void) {\nreturn\t42; // a very long comment to overflow the current viewport\n}\n";
    char md_a[256],md_b[256],copy[256]; size_t n;
    amdt_document *da,*db,*empty=parse("~~~c\n~~~\n");
    amdt_cairo_bidi_page *pa,*pb,*pe;
    amdt_cairo_bitmap *ra=NULL,*rb=NULL;
    const amdt_bidi_page_box *a,*b,*e;
    uint32_t x,y,i,tabs=0,w,h;
    CHECK(snprintf(md_a,sizeof(md_a),"```c\n%s```\n",code)>0);
    CHECK(snprintf(md_b,sizeof(md_b),"~~~c\n%s~~~\n",code)>0);
    da=parse(md_a); db=parse(md_b); pa=page(da,230); pb=page(db,230); pe=page(empty,230);
    a=amdt_cairo_bidi_page_box(pa,0); b=amdt_cairo_bidi_page_box(pb,0); e=amdt_cairo_bidi_page_box(pe,0);
    CHECK(a->literal && !a->display && !a->geometry && b->literal && e->literal);
    CHECK(amdt_cairo_bidi_page_width(pa)>230 && amdt_cairo_bidi_page_width(pa)==amdt_cairo_bidi_page_width(pb));
    CHECK(a->height==b->height && amdt_layout_line_count(a->literal)==4);
    for(i=0;i<amdt_layout_fragment_count(a->literal);i++)
        if(amdt_layout_fragment(a->literal,i)->flags&AMDT_FRAGMENT_TAB) tabs++;
    CHECK(tabs==1);
    OK(amdt_action_copy_code(da,copy_hit(pa,a),copy,sizeof(copy),&n)); CHECK(n==strlen(code) && !strcmp(copy,code));
    OK(amdt_action_copy_code(db,copy_hit(pb,b),copy,sizeof(copy),&n)); CHECK(n==strlen(code) && !strcmp(copy,code));
    OK(amdt_action_copy_code(empty,copy_hit(pe,e),copy,sizeof(copy),&n)); CHECK(!n && !copy[0]);
    {
        amdt_cairo_bidi_page *tiny=page(empty,5);
        const amdt_bidi_page_box *box=amdt_cairo_bidi_page_box(tiny,0);
        const amdt_line *header=amdt_layout_line(box->literal,0);
        uint32_t x=box->x+(header->x+header->width-header->action_width/2)/64;
        uint32_t y=box->y+(header->y+header->ascent/2)/64;
        CHECK(amdt_cairo_bidi_page_width(tiny)>=34);
        CHECK(amdt_cairo_bidi_page_action_at(tiny,5,5,2,2,x-2,y-2).kind==AMDT_ACTION_COPY_CODE);
        amdt_cairo_bidi_page_free(tiny);
    }
    w=amdt_cairo_bidi_page_width(pa); h=amdt_cairo_bidi_page_height(pa);
    OK(amdt_cairo_bidi_page_render(pa,w,h,0,0,NULL,NULL,&ra));
    OK(amdt_cairo_bidi_page_render(pb,w,h,0,0,NULL,NULL,&rb));
    for(y=0;y<h;y++) for(x=0;x<w;x++) CHECK(pixel(ra,x,y)==pixel(rb,x,y));
    compare_legacy(da,pa,230);
    printf("  both fence forms, 1 tab, %zu exact nonempty block bytes, empty copy button, overflow %u px\n",strlen(code),w);
    amdt_cairo_bitmap_free(ra); amdt_cairo_bitmap_free(rb);
    amdt_cairo_bidi_page_free(pa); amdt_cairo_bidi_page_free(pb); amdt_cairo_bidi_page_free(pe);
    amdt_free(da); amdt_free(db); amdt_free(empty);
}
static void selection_tabs_blank_lines_and_reflow(void)
{
    amdt_document *d=parse("ABC אבג\n\n~~~c\nint\tn = 42;\n\n// é\n~~~\n\nمرحبا AROS\n");
    amdt_cairo_bidi_page *p=page(d,320),*q=page(d,180);
    const amdt_bidi_page_box *b=amdt_cairo_bidi_page_box(p,1);
    uint32_t leaf=amdt_get_node(d,b->block)->first_child,i,j;
    amdt_view text=amdt_string(d,amdt_get_node(d,leaf)->text);
    amdt_bidi_page_position a=find(p,leaf,0,AMDT_DISPLAY_AFTER),z=find(p,leaf,(uint32_t)text.length,AMDT_DISPLAY_BEFORE);
    amdt_bidi_page_position a2=find(q,leaf,0,AMDT_DISPLAY_AFTER),z2=find(q,leaf,(uint32_t)text.length,AMDT_DISPLAY_BEFORE),hit;
    amdt_selection r,t; char copy[256],other[256]; size_t n,m;
    amdt_caret caret;
    amdt_cairo_bitmap *img=NULL,*plain=NULL,*selected=NULL,*cursor=NULL;
    CHECK(a.scope==1 && z.scope==1 && a2.scope==1 && z2.scope==1);
    OK(amdt_cairo_bidi_page_selection(p,z,a,&r));
    OK(amdt_cairo_bidi_page_selection(q,a2,z2,&t));
    OK(amdt_selection_copy(d,&r,copy,sizeof(copy),&n));
    OK(amdt_selection_copy(d,&t,other,sizeof(other),&m));
    CHECK(n==text.length && m==n && !memcmp(copy,text.data,n) && !memcmp(copy,other,n));
    for(i=0;i<amdt_layout_line_count(b->literal);i++) {
        const amdt_line *line=amdt_layout_line(b->literal,i);
        if(line->flags&AMDT_LINE_CODE_HEADER) continue;
        if(!line->fragment_count) {
            CHECK(i==2);
            OK(amdt_cairo_bidi_page_caret_at(p,b->x,b->y+(line->y+line->ascent/2)/64,0,0,&hit));
            OK(amdt_cairo_bidi_page_semantic(p,hit,&caret));
            CHECK(hit.scope==1 && caret.offset==12 && text.data[caret.offset]=='\n');
        }
        for(j=0;j<line->fragment_count;j++) {
            const amdt_fragment *f=amdt_layout_fragment(b->literal,line->first_fragment+j);
            if(f->flags&AMDT_FRAGMENT_TAB) {
                const uint32_t y=b->y+(line->y+line->ascent/2)/64;
                OK(amdt_cairo_bidi_page_caret_at(p,b->x+f->x/64,y,0,0,&hit));
                OK(amdt_cairo_bidi_page_semantic(p,hit,&caret)); CHECK(caret.offset==f->offset);
                OK(amdt_cairo_bidi_page_caret_at(p,b->x+(f->x+f->advance-64)/64,y,0,0,&hit));
                OK(amdt_cairo_bidi_page_semantic(p,hit,&caret)); CHECK(caret.offset==f->offset+1);
            }
        }
    }
    /* Combining sequence e + acute remains whole; no interior caret. */
    for(i=0;i+2<text.length;i++) if(text.data[i]=='e' && (unsigned char)text.data[i+1]==0xcc) {
        CHECK(amdt_cairo_bidi_page_find_semantic(p,(amdt_caret){leaf,i+1},AMDT_DISPLAY_AFTER,&hit)==AMDT_INVALID_ARGUMENT);
        break;
    }
    CHECK(i+2<text.length);
    {
        uint32_t w=320,h=amdt_cairo_bidi_page_height(p),x,y,changed=0,caret_changed=0;
        amdt_bidi_page_position literal_caret=find(p,leaf,4,AMDT_DISPLAY_BEFORE);
        OK(amdt_cairo_bidi_page_render(p,w,h,0,0,NULL,NULL,&plain));
        OK(amdt_cairo_bidi_page_render(p,w,h,0,0,&r,NULL,&selected));
        OK(amdt_cairo_bidi_page_render(p,w,h,0,0,&r,&literal_caret,&cursor));
        for(y=0;y<h;y++) for(x=0;x<w;x++) {
            if(pixel(plain,x,y)!=pixel(selected,x,y)) {
                CHECK(y>=b->y+28 && y<b->y+b->height); changed++;
            }
            if(pixel(selected,x,y)!=pixel(cursor,x,y)) {
                CHECK(y>=b->y+28 && y<b->y+b->height); caret_changed++;
            }
        }
        CHECK(changed>100 && caret_changed>0);
        printf("  literal selection: %u changed pixels, caret: %u pixels\n",changed,caret_changed);
        amdt_cairo_bitmap_free(plain); amdt_cairo_bitmap_free(selected); amdt_cairo_bitmap_free(cursor);
    }
    /* Select across prose, code and RTL prose. Preserve literal bytes. */
    {
        const amdt_bidi_page_box *first=amdt_cairo_bidi_page_box(p,0),*last=amdt_cairo_bidi_page_box(p,2);
        OK(amdt_cairo_bidi_page_find(p,first->block,first->group,0,AMDT_DISPLAY_AFTER,&a));
        OK(amdt_cairo_bidi_page_find(p,last->block,last->group,(uint32_t)amdt_display_text(last->display).length,AMDT_DISPLAY_BEFORE,&z));
        OK(amdt_cairo_bidi_page_selection(p,z,a,&r));
        OK(amdt_selection_copy(d,&r,copy,sizeof(copy),&n));
        CHECK(strstr(copy,"ABC אבג\nint\tn = 42;\n\n// é\n\nمرحبا AROS")!=NULL);
    }
    OK(amdt_cairo_bidi_page_render(p,320,amdt_cairo_bidi_page_height(p),0,0,&r,&a,&img));
    printf("  %zu literal bytes plus cross-prose selection, tab edges, blank line and combining cluster; restored after resize\n",text.length);
    amdt_cairo_bitmap_free(img); amdt_cairo_bidi_page_free(p); amdt_cairo_bidi_page_free(q); amdt_free(d);
}
static void inert_html(void)
{
    amdt_document *d=parse("<div>\n<a href=\"javascript:bad()\">not a live link</a>\n</div>\n");
    amdt_cairo_bidi_page *p=page(d,240);
    const amdt_bidi_page_box *b=amdt_cairo_bidi_page_box(p,0);
    uint32_t leaf=amdt_get_node(d,b->block)->first_child,x,y; char copy[256]; size_t n;
    amdt_view text=amdt_string(d,amdt_get_node(d,leaf)->text);
    amdt_bidi_page_position a=find(p,leaf,0,AMDT_DISPLAY_AFTER),z=find(p,leaf,(uint32_t)text.length,AMDT_DISPLAY_BEFORE);
    amdt_selection r;
    CHECK(b->literal && amdt_get_node(d,b->block)->kind==AMDT_HTML_BLOCK);
    OK(amdt_cairo_bidi_page_selection(p,a,z,&r));
    OK(amdt_selection_copy(d,&r,copy,sizeof(copy),&n));
    CHECK(n==text.length && !memcmp(copy,text.data,n));
    for(y=b->y;y<b->y+b->height;y+=3) for(x=b->x;x<b->x+b->width;x+=3)
        CHECK(amdt_cairo_bidi_page_action_at(p,amdt_cairo_bidi_page_width(p),amdt_cairo_bidi_page_height(p),x,y,0,0).kind==AMDT_ACTION_NONE);
    compare_legacy(d,p,240);
    amdt_cairo_bidi_page_free(p); amdt_free(d);
}
static void mixed_raster_and_syntax(void)
{
    amdt_document *d=parse("# AROS Markdown\n\nABC אבג — مرحبا\n\n~~~c\nint answer = 42;\n\tprintf(\"hello\");\n~~~\n\n> **Code example** — שלום\n>\n> ~~~js\n> const value = 7;\n> ~~~\n\n| Type | Value |\n| --- | ---: |\n| Text | [שלום](#destino) |\n\n<div>Inert HTML</div>\n\n## Destino\n\nEnd.\n");
    amdt_cairo_bidi_page *p=page(d,390);
    amdt_cairo_bitmap *on=NULL,*off=NULL,*repeat=NULL,*crop=NULL;
    amdt_bidi_page_render_options opts={NULL,NULL,0};
    uint32_t w=amdt_cairo_bidi_page_width(p),h=amdt_cairo_bidi_page_height(p),i,x,y,changed=0,codes=0;
    amdt_bidi_page_stats stats=amdt_cairo_bidi_page_statistics(p);
    CHECK(stats.literal_blocks==3 && stats.literal_bytes>0 && stats.literal_fragments>0);
    OK(amdt_cairo_bidi_page_render(p,w,h,0,0,NULL,NULL,&on));
    OK(amdt_cairo_bidi_page_render(p,w,h,0,0,NULL,NULL,&repeat));
    OK(amdt_cairo_bidi_page_render_ex(p,w,h,0,0,&opts,&off));
    for(i=0;i<amdt_cairo_bidi_page_count(p);i++) {
        const amdt_bidi_page_box *b=amdt_cairo_bidi_page_box(p,i);
        if(amdt_get_node(d,b->block)->kind==AMDT_CODE_BLOCK) { copy_hit(p,b); codes++; }
    }
    CHECK(codes==2);
    for(y=0;y<h;y++) for(x=0;x<w;x++) {
        uint32_t v=pixel(on,x,y);
        CHECK(v==pixel(repeat,x,y));
        if(v!=pixel(off,x,y)) {
            int found=0;
            for(i=0;i<amdt_cairo_bidi_page_count(p);i++) {
                const amdt_bidi_page_box *b=amdt_cairo_bidi_page_box(p,i);
                if(amdt_get_node(d,b->block)->kind==AMDT_CODE_BLOCK && y>=b->y+28 && y<b->y+b->height) found=1;
            }
            CHECK(found); changed++;
        }
    }
    CHECK(changed>100);
    /* Both axes scroll with the same syntax-on pixels (bounded Cairo
     * antialias clipping tolerance as the existing bidi page tests). */
    OK(amdt_cairo_bidi_page_render(p,w-30,h-40,13,19,NULL,NULL,&crop));
    {
        uint32_t diff=0,max_delta=0;
        for(y=0;y<h-40;y++) for(x=0;x<w-30;x++) {
            uint32_t a=pixel(crop,x,y),b=pixel(on,x+13,y+19),k;
            if(a==b) continue;
            diff++;
            for(k=0;k<32;k+=8) {
                uint32_t av=(a>>k)&255,bv=(b>>k)&255,delta=av>bv?av-bv:bv-av;
                if(delta>max_delta) max_delta=delta;
            }
        }
        CHECK(diff<=(w-30)*(h-40)/1000+1 && max_delta<=4);
        printf("  mixed page crop: %u differing pixels, max delta %u\n",diff,max_delta);
    }
    OK(amdt_cairo_bitmap_png(on,png_path));
    printf("  %u syntax-toggle pixels, %u literal blocks, %u literal bytes, %u fragments\n",changed,stats.literal_blocks,stats.literal_bytes,stats.literal_fragments);
    amdt_cairo_bitmap_free(on); amdt_cairo_bitmap_free(off); amdt_cairo_bitmap_free(repeat); amdt_cairo_bitmap_free(crop);
    amdt_cairo_bidi_page_free(p); amdt_free(d);
}
typedef struct { uint32_t calls,limit; } cancellation;
static int cancel(void *ctx) { cancellation *c=ctx; return ++c->calls>=c->limit; }
static void literal_limits(void)
{
    amdt_document *d=parse("~~~c\nint x;\n~~~\n\n~~~c\n\tint y;\n~~~\n"),*rtl=parse("~~~\nمرحبا\n~~~\n");
    amdt_cairo_bidi_page *p=(amdt_cairo_bidi_page *)1; amdt_bidi_page_options o;
    cancellation c={0,9};
    amdt_bidi_page_options_init(&o); o.max_literal_bytes=9;
    CHECK(amdt_cairo_bidi_page_build(d,&fonts.fonts,200,&o,&p)==AMDT_LIMIT && !p);
    amdt_bidi_page_options_init(&o); o.max_literal_fragments=1;
    CHECK(amdt_cairo_bidi_page_build(d,&fonts.fonts,200,&o,&p)==AMDT_LIMIT && !p);
    amdt_bidi_page_options_init(&o); o.max_glyphs=2;
    CHECK(amdt_cairo_bidi_page_build(d,&fonts.fonts,200,&o,&p)==AMDT_LIMIT && !p);
    amdt_bidi_page_options_init(&o); o.cancel=cancel; o.cancel_context=&c;
    CHECK(amdt_cairo_bidi_page_build(d,&fonts.fonts,200,&o,&p)==AMDT_CANCELLED && !p);
    CHECK(amdt_cairo_bidi_page_build(rtl,&fonts.fonts,200,NULL,&p)!=AMDT_OK && !p);
    p=page(d,200); CHECK(amdt_cairo_bidi_page_statistics(p).literal_blocks==2);
    amdt_cairo_bidi_page_free(p); amdt_free(d); amdt_free(rtl);
}
int main(int argc,char **argv)
{
    uint32_t groups=0;
    CHECK(argc==3); png_path=argv[2]; OK(host_fonts_load(argv[1],&fonts));
    RUN(fences_and_copy_controls); RUN(selection_tabs_blank_lines_and_reflow);
    RUN(inert_html); RUN(mixed_raster_and_syntax); RUN(literal_limits);
    host_fonts_free(&fonts); printf("%u bidi literal integration groups passed\n",groups); return 0;
}
