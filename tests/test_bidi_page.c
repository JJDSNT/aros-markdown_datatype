#include "amdt_cairo_bidi_page.h"
#include "../tools/host_fonts.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if(!(x)) { fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while(0)
#define OK(x) do { amdt_status status_=(x); if(status_!=AMDT_OK) { fprintf(stderr,"%s:%d: %s: %s\n",__FILE__,__LINE__,#x,amdt_status_name(status_)); exit(1); } } while(0)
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
    amdt_cairo_bidi_page *p=NULL;
    OK(amdt_cairo_bidi_page_build(d,&fonts.fonts,width,NULL,&p));
    CHECK(p && amdt_cairo_bidi_page_width(p)>=width); return p;
}
static amdt_bidi_page_position find(const amdt_cairo_bidi_page *p,uint32_t i,uint32_t off,amdt_display_affinity a)
{
    amdt_bidi_page_position pos;
    const amdt_bidi_page_box *b=amdt_cairo_bidi_page_box(p,i);
    OK(amdt_cairo_bidi_page_find(p,b->block,b->group,off,a,&pos));
    CHECK(pos.scope==i); return pos;
}
static uint32_t pixel(const amdt_cairo_bitmap *b,uint32_t x,uint32_t y)
{
    uint32_t v; OK(amdt_cairo_bitmap_pixel(b,x,y,&v)); return v;
}
static void crop_matches(const amdt_cairo_bidi_page *p,const amdt_cairo_bitmap *full,
                         uint32_t sx,uint32_t sy,uint32_t w,uint32_t h,
                         const amdt_selection *r,const amdt_bidi_page_position *caret)
{
    amdt_cairo_bitmap *crop=NULL; uint32_t x,y;
    CHECK(sx+w<=amdt_cairo_bitmap_width(full) && sy+h<=amdt_cairo_bitmap_height(full));
    OK(amdt_cairo_bidi_page_render(p,w,h,sx,sy,r,caret,&crop));
    /* Cairo/FreeType clipping can round an antialias edge differently
     * between a full image and a clipped viewport. Bound both pixel
     * population and per-channel delta; repeated same-viewport raster
     * must still be byte-identical. */
    {
        uint32_t diff=0,max_delta=0;
        for(y=0;y<h;y++) for(x=0;x<w;x++) {
            uint32_t a=pixel(crop,x,y),b=pixel(full,sx+x,sy+y),i;
            if(a==b) continue;
            diff++;
            for(i=0;i<32;i+=8) {
                uint32_t av=(a>>i)&255,bv=(b>>i)&255,delta=av>bv?av-bv:bv-av;
                if(delta>max_delta) max_delta=delta;
            }
        }
        CHECK(max_delta<=4 && diff<=w*h/1000+1);
        printf("  crop %ux%u: %u differing pixels; maximum channel delta %u\n",w,h,diff,max_delta);
    }
    amdt_cairo_bitmap_free(crop);
}
static void hierarchy_and_reflow(void)
{
    amdt_document *d=parse("# AROS Markdown\n\nABC אבג DEF\n\n> שלום AROS\n>\n> 3. أول بند\n>    - sub אבג\n>    - item 2\n> 4. next\n\n---\n\n- [x] feito\n- [ ] חדש\n\n## Destino\n\nLast paragraph\n");
    amdt_cairo_bidi_page *p=page(d,320),*q=page(d,180);
    uint32_t i,groups=0,heads=0,quotes=0,prev=0;
    CHECK(amdt_cairo_bidi_page_width(p)==320 && amdt_cairo_bidi_page_width(q)>=180);
    CHECK(amdt_cairo_bidi_page_count(p)==amdt_cairo_bidi_page_count(q));
    for(i=0;i<amdt_cairo_bidi_page_count(p);i++) {
        const amdt_bidi_page_box *b=amdt_cairo_bidi_page_box(p,i),*c=amdt_cairo_bidi_page_box(q,i);
        const amdt_node *n=amdt_get_node(d,b->block);
        CHECK(b->block==c->block && b->group==c->group && b->y>=prev);
        CHECK(b->geometry && b->display && b->width && b->height);
        if(b->group!=AMDT_NONE) { CHECK(n->kind==AMDT_LIST_ITEM && b->x>12); groups++; }
        if(n->kind==AMDT_HEADING) heads++;
        if(n->parent!=AMDT_NONE && amdt_get_node(d,n->parent)->kind==AMDT_QUOTE) { CHECK(b->x==30); quotes++; }
        prev=b->y+b->height;
    }
    CHECK(groups==6 && heads==2 && quotes==1);
    CHECK(amdt_cairo_bidi_page_height(q)>amdt_cairo_bidi_page_height(p));
    printf("  %u semantic scopes; %u tight list groups; heights %u -> %u px\n",amdt_cairo_bidi_page_count(p),groups,amdt_cairo_bidi_page_height(p),amdt_cairo_bidi_page_height(q));
    amdt_cairo_bidi_page_free(q); amdt_cairo_bidi_page_free(p); amdt_free(d);
}
static void cross_scope_selection(void)
{
    amdt_document *d=parse("ABC אבג DEF\n\nمرحبا AROS\n\n## End\n");
    amdt_cairo_bidi_page *p=page(d,240),*q=page(d,120);
    const amdt_bidi_page_box *last=amdt_cairo_bidi_page_box(p,1);
    amdt_bidi_page_position a=find(p,0,4,AMDT_DISPLAY_AFTER),b=find(p,1,(uint32_t)amdt_display_text(last->display).length,AMDT_DISPLAY_BEFORE);
    amdt_bidi_page_position r1=find(q,0,4,AMDT_DISPLAY_AFTER),r2=find(q,1,(uint32_t)amdt_display_text(last->display).length,AMDT_DISPLAY_BEFORE);
    amdt_selection s,t; char copy[256],other[256]; size_t n,m;
    amdt_cairo_bitmap *plain=NULL,*selected=NULL;
    uint32_t changes=0,i,x,y,w=240,h=amdt_cairo_bidi_page_height(p),seen[3]={0};
    OK(amdt_cairo_bidi_page_selection(p,b,a,&s)); /* reversed drag */
    OK(amdt_cairo_bidi_page_selection(q,r1,r2,&t));
    CHECK(s.start.node==t.start.node && s.start.offset==t.start.offset &&
          s.end.node==t.end.node && s.end.offset==t.end.offset);
    OK(amdt_selection_copy(d,&s,copy,sizeof(copy),&n));
    OK(amdt_selection_copy(d,&t,other,sizeof(other),&m));
    CHECK(n==strlen("אבג DEF\nمرحبا AROS") && m==n && !memcmp(copy,other,n) && !strcmp(copy,"אבג DEF\nمرحبا AROS"));
    OK(amdt_cairo_bidi_page_render(p,w,h,0,0,NULL,NULL,&plain));
    OK(amdt_cairo_bidi_page_render(p,w,h,0,0,&s,NULL,&selected));
    for(y=0;y<h;y++) for(x=0;x<w;x++) if(pixel(plain,x,y)!=pixel(selected,x,y)) {
        changes++;
        for(i=0;i<3;i++) {
            const amdt_bidi_page_box *box=amdt_cairo_bidi_page_box(p,i);
            if(y>=box->y && y<box->y+box->height) { seen[i]++; break; }
        }
        CHECK(i<2);
    }
    CHECK(changes && seen[0] && seen[1] && !seen[2]);
    crop_matches(p,selected,3,15,200,40,&s,NULL);
    printf("  %zu copied bytes across scopes, %u changed pixels, logical range retained after resize\n",n,changes);
    amdt_cairo_bitmap_free(plain); amdt_cairo_bitmap_free(selected);
    amdt_cairo_bidi_page_free(q); amdt_cairo_bidi_page_free(p); amdt_free(d);
}
static void table_alignment_and_overflow(void)
{
    amdt_document *d=parse("| L | C | R |\n| :--- | :---: | ---: |\n| אבג | ABC | שלום |\n| WWWWWWWWWWWWWWWWWWW | | مرحبا |\n");
    amdt_cairo_bidi_page *p=page(d,270);
    uint32_t i,c,cols=3;
    CHECK(amdt_cairo_bidi_page_count(p)==9 && amdt_cairo_bidi_page_width(p)>270);
    for(i=0;i<9;i++) {
        const amdt_bidi_page_box *b=amdt_cairo_bidi_page_box(p,i);
        CHECK(b->cell_width && b->cell_height && b->x==b->cell_x+6 && b->y==b->cell_y+6);
        CHECK(b->width==b->cell_width-12);
        if(i%cols!=0) {
            const amdt_bidi_page_box *a=amdt_cairo_bidi_page_box(p,i-1);
            CHECK(b->cell_x==a->cell_x+a->cell_width && b->cell_y==a->cell_y && b->cell_height==a->cell_height);
        }
        if(i>=cols) {
            const amdt_bidi_page_box *a=amdt_cairo_bidi_page_box(p,i-cols);
            CHECK(b->cell_x==a->cell_x && b->cell_width==a->cell_width && b->cell_y==a->cell_y+a->cell_height);
        }
        for(c=0;c<amdt_bidi_geometry_line_count(b->geometry);c++) {
            const amdt_bidi_visual_line *l=amdt_bidi_geometry_line(b->geometry,c);
            uint32_t spare=b->width*64-l->width;
            CHECK(l->width<=b->width*64);
            CHECK(l->x==(i%cols==0?0:i%cols==1?spare/2:spare));
        }
    }
    {
        amdt_bidi_page_position a=find(p,3,0,AMDT_DISPLAY_AFTER);
        const amdt_bidi_page_box *last=amdt_cairo_bidi_page_box(p,5);
        amdt_bidi_page_position b=find(p,5,(uint32_t)amdt_display_text(last->display).length,AMDT_DISPLAY_BEFORE);
        amdt_selection r; char buf[128]; size_t n;
        OK(amdt_cairo_bidi_page_selection(p,a,b,&r));
        OK(amdt_selection_copy(d,&r,buf,sizeof(buf),&n));
        CHECK(!strcmp(buf,"אבג\tABC\tשלום"));
    }
    {
        const amdt_bidi_page_box *last=amdt_cairo_bidi_page_box(p,8);
        amdt_bidi_page_position a=find(p,6,0,AMDT_DISPLAY_AFTER);
        amdt_bidi_page_position b=find(p,8,(uint32_t)amdt_display_text(last->display).length,AMDT_DISPLAY_BEFORE);
        amdt_selection r; char buf[128]; size_t n;
        amdt_cairo_bitmap *full=NULL; uint32_t w=amdt_cairo_bidi_page_width(p),h=amdt_cairo_bidi_page_height(p);
        OK(amdt_cairo_bidi_page_selection(p,a,b,&r));
        OK(amdt_selection_copy(d,&r,buf,sizeof(buf),&n));
        CHECK(!strcmp(buf,"WWWWWWWWWWWWWWWWWWW\t\tمرحبا"));
        OK(amdt_cairo_bidi_page_render(p,w,h,0,0,&r,NULL,&full));
        crop_matches(p,full,w-230,6,220,h-12,&r,NULL);
        amdt_cairo_bitmap_free(full);
    }
    CHECK(!amdt_bidi_geometry_stop_count(amdt_cairo_bidi_page_box(p,7)->geometry));
    printf("  table overflow from 270 to %u px, 3 aligned columns, empty cell retained\n",amdt_cairo_bidi_page_width(p));
    amdt_cairo_bidi_page_free(p); amdt_free(d);
}
static void link_scroll_anchor_and_page_raster(void)
{
    amdt_document *d=parse("# AROS Markdown\n\nABC [אבג](#destino) DEF — مرحبا AROS\n\n> Mixed text: שלום 123 Markdown\n\n3. العربية and Latin\n   - [x] **seleção** אבג\n   - another item\n4. next\n\n| Language | Example |\n| :--- | ---: |\n| Hebrew | [שלום](#destino) 123 |\n| Arabic | مرحبا AROS |\n\n## Destino\n\nEnd of document.\n");
    amdt_cairo_bidi_page *p=page(d,370),*q=page(d,235);
    amdt_cairo_bitmap *full=NULL,*repeat=NULL;
    amdt_bidi_page_position start=find(p,1,0,AMDT_DISPLAY_AFTER),end;
    amdt_selection r; amdt_navigation nav;
    uint32_t i,j,h=amdt_cairo_bidi_page_height(p),w=amdt_cairo_bidi_page_width(p),links=0,old_y=0,new_y=0;
    end=find(p,2,11,AMDT_DISPLAY_BEFORE); /* ASCII prefix of quotation */
    OK(amdt_cairo_bidi_page_selection(p,start,end,&r));
    for(i=0;i<amdt_cairo_bidi_page_count(p);i++) {
        const amdt_bidi_page_box *b=amdt_cairo_bidi_page_box(p,i);
        for(j=0;j<amdt_bidi_geometry_cluster_count(b->geometry);j++) {
            const amdt_bidi_visual_cluster *c=amdt_bidi_geometry_cluster(b->geometry,j);
            const amdt_bidi_visual_line *l=amdt_bidi_geometry_line(b->geometry,c->line);
            if(c->link!=AMDT_NONE && c->width>=128) {
                uint32_t x=b->x+(c->x+c->width/2)/64,y=b->y+(l->y+l->height/2)/64;
                uint32_t sx=x>10?x-10:0,sy=y>10?y-10:0;
                amdt_action act=amdt_cairo_bidi_page_action_at(p,32,32,(int32_t)(x-sx),(int32_t)(y-sy),sx,sy);
                amdt_bidi_page_position pos;
                CHECK(act.kind==AMDT_ACTION_LINK && act.node==c->link);
                OK(amdt_cairo_bidi_page_caret_at(p,(int32_t)(x-sx),(int32_t)(y-sy),sx,sy,&pos));
                CHECK(pos.scope==i);
                CHECK(amdt_cairo_bidi_page_action_at(p,1,1,10,10,sx,sy).kind==AMDT_ACTION_NONE);
                OK(amdt_action_navigation(d,act,&nav));
                CHECK(amdt_cairo_bidi_page_anchor_scroll(p,&nav,&old_y));
                CHECK(amdt_cairo_bidi_page_anchor_scroll(q,&nav,&new_y));
                links++;
            }
        }
    }
    CHECK(links>=6 && old_y>0 && new_y>old_y);
    OK(amdt_cairo_bidi_page_render(p,w,h,0,0,&r,&end,&full));
    OK(amdt_cairo_bidi_page_render(p,w,h,0,0,&r,&end,&repeat));
    for(i=0;i<h;i++) for(j=0;j<w;j++) CHECK(pixel(full,j,i)==pixel(repeat,j,i));
    /* Raster evidence in every nonempty scope, not just overall pixel
     * equality: catches an origin-axis mixup or wrong clipping. */
    for(i=0;i<amdt_cairo_bidi_page_count(p);i++) {
        const amdt_bidi_page_box *box=amdt_cairo_bidi_page_box(p,i);
        uint32_t dark=0,x,y;
        if(!amdt_bidi_geometry_cluster_count(box->geometry)) continue;
        for(y=box->y;y<box->y+box->height;y++) for(x=box->x;x<box->x+box->width;x++) {
            uint32_t v=pixel(full,x,y);
            if(((v>>16)&255)<100 && ((v>>8)&255)<120) dark++;
        }
        CHECK(dark>0);
    }
    crop_matches(p,full,8,30,w-20,100,&r,&end);
    crop_matches(p,full,20,old_y-50,w-30,70,&r,&end);
    OK(amdt_cairo_bitmap_png(full,png_path));
    printf("  %u exact scrolled link hits; anchor Y %u -> %u; repeat raster identical; cropped views bounded\n",links,old_y,new_y);
    amdt_cairo_bitmap_free(full); amdt_cairo_bitmap_free(repeat);
    amdt_cairo_bidi_page_free(q); amdt_cairo_bidi_page_free(p); amdt_free(d);
}
typedef struct { uint32_t calls,limit; } cancellation;
static int cancel(void *ctx) { cancellation *c=ctx; return ++c->calls>=c->limit; }
static void failures_and_empty(void)
{
    amdt_document *d=parse("hello\n\nשלום\n\nمرحبا\n"),*code=parse("abc\n\n~~~c\nשלום\n~~~\n");
    amdt_document *empty=parse(""),*html=parse("<div>unsafe</div>\n");
    amdt_bidi_page_options o; amdt_cairo_bidi_page *p=(amdt_cairo_bidi_page *)1;
    amdt_bidi_page_position pos; amdt_cairo_bitmap *b=NULL;
    cancellation c={0,12};
    amdt_bidi_page_options_init(&o); o.max_scopes=1;
    CHECK(amdt_cairo_bidi_page_build(d,&fonts.fonts,200,&o,&p)==AMDT_LIMIT && !p);
    amdt_bidi_page_options_init(&o); o.max_lines=1;
    CHECK(amdt_cairo_bidi_page_build(d,&fonts.fonts,200,&o,&p)==AMDT_LIMIT && !p);
    amdt_bidi_page_options_init(&o); o.max_probes=1;
    CHECK(amdt_cairo_bidi_page_build(d,&fonts.fonts,200,&o,&p)==AMDT_LIMIT && !p);
    amdt_bidi_page_options_init(&o); o.cancel=cancel; o.cancel_context=&c;
    CHECK(amdt_cairo_bidi_page_build(d,&fonts.fonts,200,&o,&p)==AMDT_CANCELLED && !p);
    p=page(code,200); CHECK(amdt_cairo_bidi_page_statistics(p).literal_rtl_fragments==1);
    amdt_cairo_bidi_page_free(p); p=NULL;
    p=page(html,200); CHECK(amdt_cairo_bidi_page_count(p)==1 && amdt_cairo_bidi_page_box(p,0)->literal);
    amdt_cairo_bidi_page_free(p); p=NULL;
    p=page(empty,200);
    CHECK(!amdt_cairo_bidi_page_count(p) && amdt_cairo_bidi_page_width(p)==200);
    CHECK(amdt_cairo_bidi_page_caret_at(p,0,0,0,0,&pos)==AMDT_INVALID_ARGUMENT);
    OK(amdt_cairo_bidi_page_render(p,200,40,0,0,NULL,NULL,&b));
    CHECK(pixel(b,0,0)==0xffffffffu);
    amdt_cairo_bitmap_free(b); b=NULL;
    CHECK(amdt_cairo_bidi_page_render(p,200,40,UINT32_MAX,0,NULL,NULL,&b)==AMDT_LIMIT && !b);
    amdt_cairo_bitmap_free(b); amdt_cairo_bidi_page_free(p);
    amdt_free(html); amdt_free(empty); amdt_free(code); amdt_free(d);
}
int main(int argc,char **argv)
{
    uint32_t groups=0;
    CHECK(argc==3); png_path=argv[2]; OK(host_fonts_load(argv[1],&fonts));
    RUN(hierarchy_and_reflow); RUN(cross_scope_selection); RUN(table_alignment_and_overflow);
    RUN(link_scroll_anchor_and_page_raster); RUN(failures_and_empty);
    host_fonts_free(&fonts);
    printf("%u bidi page groups passed\n",groups); return 0;
}
