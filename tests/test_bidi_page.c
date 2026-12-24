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
    /* Cairo composes a glyph run by another route when the viewport cuts it,
     * which can lose a column of antialiasing in that run, also with no
     * skipping of blocks or lines on our side. So only text cut by an edge may
     * differ, in a few pixels; everything else must be identical. */
    {
        enum { CUT=40 }; /* no line of these pages is taller */
        uint32_t cut=0,inside=0;
        for(y=0;y<h;y++) for(x=0;x<w;x++) {
            if(pixel(crop,x,y)==pixel(full,sx+x,sy+y)) continue;
            if(y<CUT || y+CUT>=h || x<CUT || x+CUT>=w) cut++; else inside++;
        }
        printf("  crop %u,%u %ux%u: %u pixels differ in cut lines, %u elsewhere\n",sx,sy,w,h,cut,inside);
        CHECK(!inside && cut<=w*h/1000+1);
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
        if(n->parent!=AMDT_NONE && amdt_get_node(d,n->parent)->kind==AMDT_QUOTE) { CHECK(b->x==40); quotes++; }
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
    {
        /* Content decides: narrow when it can be, wrapped inside the page when
         * it must, with every column between its longest word and its text. */
        amdt_document *small=parse("| a | b |\n|---|---|\n| c | d |\n"),*wide=parse("| a | b |\n|---|---|\n| one two three four five six seven | a few words more than fit here |\n");
        amdt_cairo_bidi_page *q=page(small,400),*r=page(wide,220);
        CHECK(amdt_cairo_bidi_page_box(q,1)->cell_x+amdt_cairo_bidi_page_box(q,1)->cell_width<100);
        CHECK(amdt_cairo_bidi_page_width(r)==220 && amdt_bidi_geometry_line_count(amdt_cairo_bidi_page_box(r,2)->geometry)>2);
        CHECK(amdt_cairo_bidi_page_box(r,3)->cell_x+amdt_cairo_bidi_page_box(r,3)->cell_width==220-12);
        amdt_cairo_bidi_page_free(q); amdt_cairo_bidi_page_free(r); amdt_free(small); amdt_free(wide);
    }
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
/* A page that keeps nothing between calls behaves as one that keeps all. */
static void cache_is_invisible(void)
{
    static const char part[]="# Títle שלום\n\nSome *styled* [link](#a) text 漢 that wraps over lines, سلام.\n\n"
        "- one\n- two\n  1. nested\n\n> quote\n> > deep\n\n| a | b |\n|:-:|--:|\n| long cell text here | 2 |\n|  | x |\n\n"
        "```c\nint x; /* code */\n```\n\n---\n\n";
    enum { REPEAT=8 };
    char *md=malloc(sizeof(part)*REPEAT);
    amdt_document *d;
    amdt_bidi_page_options o;
    amdt_cairo_bidi_page *all=NULL,*none=NULL;
    amdt_bidi_page_position a,b,from;
    amdt_cairo_bitmap *full=NULL;
    amdt_selection sa,sb;
    uint32_t i,h,steps=0,seed=1;
    CHECK(md); md[0]=0; for(i=0;i<REPEAT;i++) strcat(md,part);
    d=parse(md); amdt_bidi_page_options_init(&o);
    o.cache_glyphs=AMDT_UNLIMITED; OK(amdt_cairo_bidi_page_build(d,&fonts.fonts,300,&o,&all));
    o.cache_glyphs=1; OK(amdt_cairo_bidi_page_build(d,&fonts.fonts,300,&o,&none));
    CHECK(amdt_cairo_bidi_page_statistics(none).cached_glyphs<200);
    h=amdt_cairo_bidi_page_height(all);
    CHECK(h==amdt_cairo_bidi_page_height(none) && h<4096 && amdt_cairo_bidi_page_width(all)==amdt_cairo_bidi_page_width(none));
    CHECK(amdt_cairo_bidi_page_count(all)==amdt_cairo_bidi_page_count(none));
    OK(amdt_cairo_bidi_page_select_all(all,&sa)); OK(amdt_cairo_bidi_page_select_all(none,&sb));
    CHECK(!memcmp(&sa.start,&sb.start,sizeof(sa.start)) && !memcmp(&sa.end,&sb.end,sizeof(sa.end)));
    /* Every caret stop forward, with both vertical moves from each. */
    OK(amdt_cairo_bidi_page_edge(all,0,&a)); OK(amdt_cairo_bidi_page_edge(none,0,&b)); from=a;
    for(;;) {
        amdt_bidi_page_position va,vb; amdt_caret ca,cb; int k;
        amdt_status s;
        CHECK(a.scope==b.scope && a.position.stop==b.position.stop && a.position.affinity==b.position.affinity);
        OK(amdt_cairo_bidi_page_semantic(all,a,&ca)); OK(amdt_cairo_bidi_page_semantic(none,b,&cb));
        CHECK(ca.node==cb.node && ca.offset==cb.offset);
        OK(amdt_cairo_bidi_page_find_semantic(none,cb,b.position.affinity,&vb));
        if(steps%7==0) for(k=-1;k<=1;k+=2) {
            s=amdt_cairo_bidi_page_vertical(all,a,k,100u*64u,&va);
            CHECK(amdt_cairo_bidi_page_vertical(none,b,k,100u*64u,&vb)==s);
            if(s==AMDT_OK) {
                uint32_t x,y,y2;
                CHECK(va.scope==vb.scope && va.position.stop==vb.position.stop);
                OK(amdt_cairo_bidi_page_caret_point(all,a,&x,&y)); OK(amdt_cairo_bidi_page_caret_point(all,va,&x,&y2));
                CHECK(k>0?y2>y:y2<y);
            }
        }
        if(steps==900) from=a;
        steps++;
        s=amdt_cairo_bidi_page_step(all,a,1,&a); CHECK(amdt_cairo_bidi_page_step(none,b,1,&b)==s);
        if(s!=AMDT_OK) break;
    }
    OK(amdt_cairo_bidi_page_edge(all,0,&b)); OK(amdt_cairo_bidi_page_selection(all,b,from,&sa));
    OK(amdt_cairo_bidi_page_render(all,300,h,0,0,&sa,&from,&full));
    for(i=0;i<24;i++) {
        uint32_t y=((seed=seed*1103515245u+12345u)>>8)%(h-90); size_t stride;
        amdt_cairo_bitmap *x=NULL,*z=NULL;
        OK(amdt_cairo_bidi_page_render(all,300,90,0,y,&sa,&from,&x));
        OK(amdt_cairo_bidi_page_render(none,300,90,0,y,&sa,&from,&z));
        { const unsigned char *px=amdt_cairo_bitmap_data(x,&stride),*pz=amdt_cairo_bitmap_data(z,NULL);
          CHECK(px && pz && stride>=1200 && !memcmp(px,pz,stride*90)); }
        amdt_cairo_bitmap_free(x); amdt_cairo_bitmap_free(z);
        if(i<4) crop_matches(none,full,0,y,300,90,&sa,&from);
    }
    /* Blocks that were only measured are made when first used, and cells may
     * be made once more, after their column is measured. */
    CHECK(amdt_cairo_bidi_page_statistics(all).cached_glyphs>800);
    CHECK(amdt_cairo_bidi_page_statistics(none).remade>100 &&
          amdt_cairo_bidi_page_statistics(all).remade<=amdt_cairo_bidi_page_count(all)+6*REPEAT);
    printf("  %u caret stops, %u blocks remade without a cache, %u with a full one\n",steps,
        amdt_cairo_bidi_page_statistics(none).remade,amdt_cairo_bidi_page_statistics(all).remade);
    amdt_cairo_bitmap_free(full); amdt_cairo_bidi_page_free(all); amdt_cairo_bidi_page_free(none);
    amdt_free(d); free(md);
}
static void shows(const char *md,const char *what,uint32_t width)
{
    amdt_document *d=parse(md);
    amdt_cairo_bidi_page *p=page(d,width);
    amdt_bidi_page_stats st=amdt_cairo_bidi_page_statistics(p);
    uint32_t h=amdt_cairo_bidi_page_height(p),i;
    for(i=0;i<3;i++) {
        amdt_cairo_bitmap *b=NULL; uint32_t y=h>200?(h-200)/2*i:0;
        OK(amdt_cairo_bidi_page_render(p,width,200,0,y,NULL,NULL,&b)); amdt_cairo_bitmap_free(b);
    }
    /* what stays is bounded by the view, not by the document */
    CHECK(st.cached_glyphs<=st.glyphs+st.scopes);
    printf("  %s: %zu KB, %u blocks, %u lines, %u px, %u of %u glyphs kept\n",what,strlen(md)/1024,st.scopes,st.lines,h,
        amdt_cairo_bidi_page_statistics(p).cached_glyphs,st.glyphs);
    amdt_cairo_bidi_page_free(p); amdt_free(d);
}
static char *repeat(const char *head,const char *part,uint32_t n)
{
    size_t h=strlen(head),k=strlen(part); char *s=malloc(h+k*n+1); uint32_t i;
    CHECK(s); memcpy(s,head,h); for(i=0;i<n;i++) memcpy(s+h+k*i,part,k);
    s[h+k*n]=0; return s;
}
/* A page built from another width is the page built from nothing. */
static void reflow_reuses_measures(void)
{
    static const uint32_t widths[]={620,300,640,90,1000,333,620};
    const char *md="# T\n\nA paragraph long enough to wrap at some of the widths, not at all. שלום\n\n- short\n- x 漢\n\n"
        "| a | b |\n|---|:-:|\n| some longer cell text to wrap | 2 |\n| | אבג |\n\n~~~\na line of code that is long\n~~~\n\n> q\n\n"
        "| x | y | z |\n|---|---|---|\n| 1 | 2 | Wort |\n";
    amdt_document *d=parse(md);
    amdt_cairo_bidi_page *old=page(d,500),*fresh,*next;
    amdt_bidi_page_options o;
    uint32_t i,j,reused=0;
    for(i=0;i<sizeof(widths)/sizeof(*widths);i++) {
        amdt_cairo_bitmap *x=NULL,*z=NULL; size_t stride; uint32_t h;
        amdt_bidi_page_options_init(&o); o.previous=old; next=NULL;
        OK(amdt_cairo_bidi_page_build(d,&fonts.fonts,widths[i],&o,&next)); fresh=page(d,widths[i]);
        amdt_cairo_bidi_page_free(old); old=next;
        h=amdt_cairo_bidi_page_height(fresh);
        CHECK(h==amdt_cairo_bidi_page_height(next) && amdt_cairo_bidi_page_width(fresh)==amdt_cairo_bidi_page_width(next));
        CHECK(amdt_cairo_bidi_page_statistics(fresh).missing==amdt_cairo_bidi_page_statistics(next).missing);
        for(j=0;j<amdt_cairo_bidi_page_count(fresh);j++) {
            amdt_bidi_page_box a=*amdt_cairo_bidi_page_box(fresh,j),b=*amdt_cairo_bidi_page_box(next,j);
            CHECK(a.x==b.x && a.y==b.y && a.width==b.width && a.height==b.height && a.cell_width==b.cell_width);
        }
        OK(amdt_cairo_bidi_page_render(fresh,widths[i],h,0,0,NULL,NULL,&x));
        OK(amdt_cairo_bidi_page_render(next,widths[i],h,0,0,NULL,NULL,&z));
        { const unsigned char *px=amdt_cairo_bitmap_data(x,&stride),*pz=amdt_cairo_bitmap_data(z,NULL);
          CHECK(px && pz && !memcmp(px,pz,stride*h)); }
        reused+=amdt_cairo_bidi_page_statistics(next).reused;
        amdt_cairo_bitmap_free(x); amdt_cairo_bitmap_free(z); amdt_cairo_bidi_page_free(fresh);
    }
    CHECK(reused>50); printf("  %u block measures reused over %u widths\n",reused,i);
    amdt_cairo_bidi_page_free(old); amdt_free(d);
}
/* Each case is above one of the former ceilings. */
static void no_size_ceiling(void)
{
    char *s;
    s=repeat("","- item\n",20000); shows(s,"short blocks",620); free(s);
    s=repeat("","some words that wrap ",12000); shows(s,"one paragraph",620); free(s);
    s=repeat("","x",100000); shows(s,"one word",620); free(s);
    s=repeat("","\xe2\x80\x8b",30000); shows(s,"zero-width breaks",620); free(s);
    s=repeat("~~~\n","int value; /* long line */ ",12000); shows(s,"one code line",620); free(s);
    s=repeat("~~~\n","int value;\n",120000); shows(s,"code lines",620); free(s);
    s=repeat("| a | b |\n|---|---|\n","| c | d |\n",12000); shows(s,"table rows",620); free(s);
    { char *a=repeat("","| h ",100),*b=repeat("","|---",100),*c=repeat("","| c ",100),*t=malloc(4000);
      CHECK(t); sprintf(t,"%s|\n%s|\n%s|\n",a,b,c); shows(t,"100 columns",620); free(a); free(b); free(c); free(t); }
    s=repeat("| a |\n|---|\n| ","w",3000); shows(s,"wide cell",620); free(s);
}
static size_t encode(uint32_t c,char *o)
{
    if(c<0x80) { o[0]=(char)c; return 1; }
    if(c<0x800) { o[0]=(char)(0xc0|c>>6); o[1]=(char)(0x80|(c&63)); return 2; }
    if(c<0x10000) { o[0]=(char)(0xe0|c>>12); o[1]=(char)(0x80|((c>>6)&63)); o[2]=(char)(0x80|(c&63)); return 3; }
    o[0]=(char)(0xf0|c>>18); o[1]=(char)(0x80|((c>>12)&63)); o[2]=(char)(0x80|((c>>6)&63)); o[3]=(char)(0x80|(c&63)); return 4;
}
/* No character may keep a document from opening: every scalar of the planes
 * with assignments in prose, between letters and in code. */
static void any_character(void)
{
    uint32_t cp=1,pages=0,marks=0;
    while(cp<0x110000) {
        char md[8192]; size_t n=0; uint32_t k,first=cp;
        amdt_document *d; amdt_cairo_bidi_page *p=NULL; amdt_cairo_bitmap *b=NULL; amdt_status s;
        char raw[2048]; size_t m=0;
        for(k=0;k<256 && cp<0x110000;cp++) {
            if(cp>=0xd800 && cp<=0xdfff) continue;
            if(cp==0x32000) cp=0xe0000;
            if(cp==0xe1000) cp=0xfff00; /* unassigned, then uniform private use */
            m+=encode(cp,raw+m); k++;
            if(k%2) raw[m++]=k%3?'a':' ';
        }
        memcpy(md,raw,m); n=m; memcpy(md+n,"\n\n~~~\n",6); n+=6; memcpy(md+n,raw,m); n+=m; memcpy(md+n,"\n~~~\n",6);
        d=parse(md); s=amdt_cairo_bidi_page_build(d,&fonts.fonts,500,NULL,&p);
        if(s==AMDT_OK) s=amdt_cairo_bidi_page_render(p,500,600,0,0,NULL,NULL,&b);
        if(s==AMDT_OK) { uint32_t i; for(i=0;i<amdt_cairo_bidi_page_count(p);i++) CHECK(amdt_cairo_bidi_page_box(p,i)); }
        if(s!=AMDT_OK) { fprintf(stderr,"U+%04X..U+%04X: %s\n",first,cp-1,amdt_status_name(s)); exit(1); }
        marks+=amdt_cairo_bidi_page_statistics(p).missing; pages++;
        amdt_cairo_bitmap_free(b); amdt_cairo_bidi_page_free(p); amdt_free(d);
    }
    CHECK(marks>1000); printf("  %u pages, %u substitute marks\n",pages,marks);
}
/* Pictures whose address is their size, as "40x30", all of one colour. */
static const amdt_document *shown_doc;
static int shown_size(void *context,uint32_t image,uint32_t *w,uint32_t *h)
{
    amdt_view v=amdt_string(shown_doc,amdt_get_node(shown_doc,image)->target);
    char s[32]; unsigned a,b;
    (void)context; CHECK(amdt_get_node(shown_doc,image)->kind==AMDT_IMAGE && v.length<sizeof(s));
    memcpy(s,v.data,v.length); s[v.length]=0;
    if(sscanf(s,"%ux%u",&a,&b)!=2) return 0;
    *w=a; *h=b; return 1;
}
static void shown_row(void *context,uint32_t image,uint32_t w,uint32_t h,uint32_t y,uint32_t *out)
{
    uint32_t x;
    (void)context; (void)image; CHECK(y<h);
    for(x=0;x<w;x++) out[x]=x<w/2?0xffff0000u:0xff0000ffu;
}
static const amdt_pictures shown={NULL,shown_size,shown_row};
static uint32_t count_pixels(const amdt_cairo_bitmap *b,uint32_t colour)
{
    uint32_t x,y,n=0;
    for(y=0;y<amdt_cairo_bitmap_height(b);y++) for(x=0;x<amdt_cairo_bitmap_width(b);x++) n+=(pixel(b,x,y)&0xffffffu)==colour;
    return n;
}
static void pictures(void)
{
    static const char md[]="Text before\n\na ![alt](20x30) b [![in *a* link](50x40)](u)\xcc\x81 ![](600x200) end\n\n"
        "\xd7\xa9\xd7\x9c ![rtl](30x30) \xd7\x9d\n\n|a|b|\n|-|-|\n|text ![wide](400x20)|![](30x30) some more text here|\n\n![not there](x)\n";
    amdt_document *d=parse(md);
    amdt_bidi_page_options o;
    amdt_cairo_bidi_page *text,*p,*q,*again;
    amdt_cairo_bitmap *b;
    amdt_bidi_page_position at,next;
    amdt_bidi_page_caret_rect r[8];
    amdt_selection s;
    amdt_action a;
    uint32_t i,n,h,steps,frame;
    shown_doc=d; amdt_bidi_page_options_init(&o);
    OK(amdt_cairo_bidi_page_build(d,&fonts.fonts,300,&o,&text));
    o.pictures=&shown; o.previous=text;
    OK(amdt_cairo_bidi_page_build(d,&fonts.fonts,300,&o,&p));
    CHECK(!amdt_cairo_bidi_page_statistics(p).reused);
    o.previous=p; OK(amdt_cairo_bidi_page_build(d,&fonts.fonts,900,&o,&q));
    CHECK(amdt_cairo_bidi_page_statistics(q).reused);
    o.previous=NULL; o.cache_glyphs=1; OK(amdt_cairo_bidi_page_build(d,&fonts.fonts,900,&o,&again));
    h=amdt_cairo_bidi_page_height(q); CHECK(h==amdt_cairo_bidi_page_height(again));
    CHECK(amdt_cairo_bidi_page_height(p)>amdt_cairo_bidi_page_height(text)+100);
    OK(amdt_cairo_bidi_page_render(q,900,h,0,0,NULL,NULL,&b));
    CHECK(count_pixels(b,0xff0000)==10*30+25*40+300*200+15*30+200*20+15*30);
    crop_matches(q,b,100,60,300,120,NULL,NULL); crop_matches(again,b,0,h/2,900,h/2,NULL,NULL);
    frame=count_pixels(b,0xa3b0c2); CHECK(frame>60); /* round the text of the missing one */
    amdt_cairo_bitmap_free(b);
    /* The one in a link is its target. */
    for(i=0;amdt_get_node(d,i)->kind!=AMDT_LINK;i++) {}
    OK(amdt_cairo_bidi_page_target(q,i,r,8,&n)); CHECK(n==1 && r[0].width>=50 && r[0].width<=51 && r[0].height>=200);
    a=amdt_cairo_bidi_page_action_at(q,900,h,(int32_t)r[0].x+20,(int32_t)(r[0].y+190),0,0); CHECK(a.kind==AMDT_ACTION_LINK && a.node==i);
    /* Through all of it with the keys: a picture is one step. */
    OK(amdt_cairo_bidi_page_edge(q,0,&at));
    for(steps=0;amdt_cairo_bidi_page_step(q,at,1,&next)==AMDT_OK;steps++) {
        amdt_caret c; amdt_bidi_page_position back;
        OK(amdt_cairo_bidi_page_semantic(q,next,&c)); OK(amdt_cairo_bidi_page_find_semantic(q,c,next.position.affinity,&back));
        at=next;
    }
    CHECK(steps>60 && steps<120);
    /* Selected ones look so. */
    OK(amdt_cairo_bidi_page_select_all(q,&s)); OK(amdt_cairo_bidi_page_render(q,900,h,0,0,&s,NULL,&b));
    CHECK(!count_pixels(b,0xff0000)); amdt_cairo_bitmap_free(b);
    /* In little room. */
    amdt_cairo_bidi_page_free(again);
    o.cache_glyphs=100; OK(amdt_cairo_bidi_page_build(d,&fonts.fonts,60,&o,&again));
    OK(amdt_cairo_bidi_page_render(again,300,400,0,0,NULL,NULL,&b)); amdt_cairo_bitmap_free(b);
    amdt_cairo_bidi_page_free(text); amdt_cairo_bidi_page_free(p); amdt_cairo_bidi_page_free(q); amdt_cairo_bidi_page_free(again);
    amdt_free(d);
}
int main(int argc,char **argv)
{
    uint32_t groups=0;
    CHECK(argc==3); png_path=argv[2]; OK(host_fonts_load(argv[1],&fonts));
    RUN(hierarchy_and_reflow); RUN(cross_scope_selection); RUN(table_alignment_and_overflow);
    RUN(link_scroll_anchor_and_page_raster); RUN(failures_and_empty);
    RUN(cache_is_invisible); RUN(reflow_reuses_measures); RUN(no_size_ceiling); RUN(any_character); RUN(pictures);
    host_fonts_free(&fonts);
    printf("%u bidi page groups passed\n",groups); return 0;
}
