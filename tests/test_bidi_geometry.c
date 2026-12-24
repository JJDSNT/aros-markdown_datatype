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
static char regular_path[4096];
static amdt_hb_font *load_hb(const char *path)
{
    unsigned char *bytes=NULL; size_t n=0; amdt_hb_font *f=NULL;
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
    fixture f={0}; amdt_options o;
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
static amdt_bidi_geometry *geometry(const fixture *f,uint32_t width)
{
    amdt_bidi_wrap_options o; amdt_bidi_wrapped *w=NULL; amdt_bidi_geometry *g=NULL;
    amdt_bidi_wrap_options_init(&o); o.width=width;
    CHECK(amdt_bidi_wrap_build(f->analysis,&fonts,&o,&w)==AMDT_OK);
    CHECK(amdt_bidi_geometry_build(w,f->display,&g)==AMDT_OK);
    amdt_bidi_wrap_free(w); /* independent of wrapped glyph lifetime */
    return g;
}
static amdt_bidi_visual_position locate(const amdt_bidi_geometry *g,uint32_t off,amdt_display_affinity aff)
{
    amdt_bidi_visual_position p={amdt_bidi_geometry_find(g,off,aff,0),aff};
    CHECK(p.stop!=AMDT_NONE); return p;
}
static void validate(const fixture *f,const amdt_bidi_geometry *g)
{
    size_t n;
    const unsigned char *flags=amdt_bidi_shape_boundaries(f->analysis,&n);
    uint32_t i,logical=0,clusters=0,stops=0;
    for(i=0;i<amdt_bidi_geometry_line_count(g);i++) {
        const amdt_bidi_visual_line *l=amdt_bidi_geometry_line(g,i);
        uint32_t j,x=l->x;
        unsigned char *seen=calloc(l->visible_length?l->visible_length:1,1);
        CHECK(seen && l->offset==logical && l->length && l->height);
        CHECK(l->first_cluster==clusters && l->first_stop==stops && l->stop_count);
        for(j=l->first_cluster;j<l->first_cluster+l->cluster_count;j++) {
            const amdt_bidi_visual_cluster *c=amdt_bidi_geometry_cluster(g,j);
            const amdt_bidi_visual_stop *left=amdt_bidi_geometry_stop(g,c->left_stop);
            const amdt_bidi_visual_stop *right=amdt_bidi_geometry_stop(g,c->right_stop);
            uint32_t k;
            amdt_bidi_visual_position p;
            amdt_display_affinity la=c->level&1?AMDT_DISPLAY_BEFORE:AMDT_DISPLAY_AFTER;
            amdt_display_affinity ra=c->level&1?AMDT_DISPLAY_AFTER:AMDT_DISPLAY_BEFORE;
            CHECK(c->line==i && c->x==x && c->length && c->offset>=l->offset &&
                  c->offset<l->offset+l->visible_length && c->length<=l->offset+l->visible_length-c->offset);
            CHECK(!c->offset || (flags[c->offset-1]&AMDT_U_GRAPHEME));
            CHECK(flags[c->offset+c->length-1]&AMDT_U_GRAPHEME);
            for(k=0;k<c->length;k++) CHECK(!seen[c->offset-l->offset+k]++);
            CHECK(left->offset==(c->level&1?c->offset+c->length:c->offset) && left->x==x);
            CHECK(right->offset==(c->level&1?c->offset:c->offset+c->length) && right->x==x+c->width);
            if(c->width>1) {
                CHECK(amdt_bidi_geometry_caret_at(g,x,l->y,&p)==AMDT_OK && p.stop==c->left_stop && p.affinity==la);
                CHECK(amdt_bidi_geometry_caret_at(g,x+c->width-1,l->y,&p)==AMDT_OK && p.stop==c->right_stop && p.affinity==ra);
                CHECK(amdt_bidi_geometry_link_at(g,x,l->y)==c->link);
            }
            x+=c->width;
        }
        for(j=0;j<l->visible_length;j++) CHECK(seen[j]==1);
        CHECK(x==l->x+l->width);
        for(j=l->first_stop;j<l->first_stop+l->stop_count;j++) {
            const amdt_bidi_visual_stop *s=amdt_bidi_geometry_stop(g,j);
            amdt_caret semantic;
            amdt_bidi_visual_position p={j,s->affinities&AMDT_VISUAL_AFTER?AMDT_DISPLAY_AFTER:AMDT_DISPLAY_BEFORE};
            CHECK(s->line==i && s->offset>=l->offset && s->offset<=l->offset+l->length);
            if(j>l->first_stop) CHECK(s->x>=amdt_bidi_geometry_stop(g,j-1)->x);
            CHECK(amdt_bidi_geometry_semantic(g,p,&semantic)==AMDT_OK);
        }
        CHECK(amdt_bidi_geometry_link_at(g,(int64_t)l->x-1,l->y)==AMDT_NONE);
        CHECK(amdt_bidi_geometry_link_at(g,l->x+l->width,l->y)==AMDT_NONE);
        logical+=l->length; clusters+=l->cluster_count; stops+=l->stop_count; free(seen);
    }
    CHECK(logical==n && clusters==amdt_bidi_geometry_cluster_count(g) && stops==amdt_bidi_geometry_stop_count(g));
}
static void discontiguous_drag_and_link(void)
{
    fixture f=build("ABC [אבג](#) DEF",AMDT_BIDI_LTR);
    amdt_bidi_geometry *g=geometry(&f,600u*64);
    amdt_bidi_visual_position a,b={AMDT_NONE,AMDT_DISPLAY_AFTER};
    amdt_bidi_display_range range;
    amdt_bidi_selection_rect rects[4],unchanged={99,99,99,99,99};
    amdt_selection selection;
    uint32_t i,count=0,linked=0;
    char copy[64]; size_t n;
    validate(&f,g);
    CHECK(amdt_bidi_geometry_caret_at(g,0,0,&a)==AMDT_OK);
    /* Drag from the first visual edge to the left half of logical alef
     * (the rightmost glyph in the RTL link). */
    for(i=0;i<amdt_bidi_geometry_cluster_count(g);i++) {
        const amdt_bidi_visual_cluster *c=amdt_bidi_geometry_cluster(g,i);
        if(c->link!=AMDT_NONE) linked++;
        if(c->offset==4) {
            CHECK(c->level&1 && c->link!=AMDT_NONE);
            CHECK(amdt_bidi_geometry_caret_at(g,c->x,0,&b)==AMDT_OK);
            CHECK(amdt_bidi_geometry_stop(g,b.stop)->offset==6);
        }
    }
    CHECK(linked==3 && b.stop!=AMDT_NONE);
    CHECK(amdt_bidi_geometry_range(g,a,b,&range)==AMDT_OK && range.start==0 && range.end==6);
    CHECK(amdt_bidi_geometry_selection(g,b,a,&selection)==AMDT_OK); /* reverse drag */
    CHECK(amdt_selection_copy(f.doc,&selection,copy,sizeof(copy),&n)==AMDT_OK && n==6 && !memcmp(copy,"ABC א",6));
    CHECK(amdt_bidi_geometry_rects(g,range,NULL,0,&count)==AMDT_OK && count==2);
    rects[0]=unchanged;
    CHECK(amdt_bidi_geometry_rects(g,range,rects,1,&count)==AMDT_LIMIT && count==2 &&
          rects[0].x==99 && rects[0].width==99);
    CHECK(amdt_bidi_geometry_rects(g,range,rects,4,&count)==AMDT_OK && count==2);
    CHECK(rects[0].line==0 && rects[1].line==0 && rects[0].x+rects[0].width<rects[1].x);
    CHECK(amdt_bidi_geometry_rects(g,(amdt_bidi_display_range){0,5},NULL,0,&count)==AMDT_INVALID_ARGUMENT);
    printf("  one logical range, %u disjoint visual rectangles; %zu logical copied bytes\n",2u,n);
    amdt_bidi_geometry_free(g); release(&f);
}
static void dual_affinity_and_traversal(void)
{
    fixture f=build("ABC [אבג](#) DEF",AMDT_BIDI_LTR);
    amdt_bidi_geometry *g=geometry(&f,600u*64);
    amdt_bidi_visual_position before=locate(g,4,AMDT_DISPLAY_BEFORE),after=locate(g,4,AMDT_DISPLAY_AFTER),pos,next;
    const amdt_bidi_visual_stop *a=amdt_bidi_geometry_stop(g,before.stop);
    const amdt_bidi_visual_stop *b=amdt_bidi_geometry_stop(g,after.stop);
    amdt_caret ca,cb; amdt_bidi_display_range range;
    uint32_t i,n=amdt_bidi_geometry_stop_count(g);
    CHECK(a->offset==b->offset && a->x!=b->x && a->line==b->line);
    CHECK(amdt_bidi_geometry_semantic(g,before,&ca)==AMDT_OK && amdt_bidi_geometry_semantic(g,after,&cb)==AMDT_OK);
    CHECK(ca.node!=cb.node);
    CHECK(amdt_bidi_geometry_range(g,before,after,&range)==AMDT_OK && range.start==range.end);
    CHECK(amdt_bidi_geometry_caret_at(g,INT64_MIN,INT64_MIN,&pos)==AMDT_OK && pos.stop==0);
    for(i=1;i<n;i++) {
        CHECK(amdt_bidi_geometry_step(g,pos,1,&next)==AMDT_OK && next.stop==i);
        pos=next;
    }
    CHECK(amdt_bidi_geometry_step(g,pos,1,&next)==AMDT_INVALID_ARGUMENT);
    for(i=n-1;i>0;i--) {
        CHECK(amdt_bidi_geometry_step(g,pos,-1,&next)==AMDT_OK && next.stop==i-1);
        pos=next;
    }
    CHECK(amdt_bidi_geometry_step(g,pos,-1,&next)==AMDT_INVALID_ARGUMENT);
    CHECK(amdt_bidi_geometry_caret_at(g,INT64_MAX,INT64_MAX,&pos)==AMDT_OK && pos.stop==n-1);
    printf("  offset 4 has two visual positions: x=%u and x=%u (26.6 px)\n",a->x,b->x);
    amdt_bidi_geometry_free(g); release(&f);
}
static void hidden_bytes_and_reflow(void)
{
    fixture f=build("AA AA  \nאב",AMDT_BIDI_AUTO_LTR);
    amdt_bidi_shaped_line *shape=NULL; uint32_t width;
    amdt_bidi_geometry *g,*wide;
    amdt_bidi_visual_position a,b,c,p;
    const amdt_bidi_visual_stop *sa,*sb,*sc;
    const amdt_bidi_visual_line *l;
    amdt_bidi_display_range range;
    amdt_selection selection; char copy[64]; size_t n;
    uint32_t count;
    CHECK(amdt_bidi_shape_line(f.analysis,0,0,2,&fonts,&shape)==AMDT_OK);
    width=amdt_bidi_shaped_width(shape); amdt_bidi_shaped_line_free(shape);
    g=geometry(&f,width); wide=geometry(&f,600u*64);
    validate(&f,g); validate(&f,wide);
    CHECK(amdt_bidi_geometry_line_count(g)==3 && amdt_bidi_geometry_line_count(wide)==2);
    a=locate(g,2,AMDT_DISPLAY_BEFORE); b=locate(g,3,AMDT_DISPLAY_BEFORE);
    c=locate(g,3,AMDT_DISPLAY_AFTER);
    sa=amdt_bidi_geometry_stop(g,a.stop); sb=amdt_bidi_geometry_stop(g,b.stop); sc=amdt_bidi_geometry_stop(g,c.stop);
    CHECK(sa->line==sb->line && sa->x==sb->x && sc->line==sa->line+1);
    CHECK(amdt_bidi_geometry_rects(g,(amdt_bidi_display_range){2,3},NULL,0,&count)==AMDT_OK && count==0);
    CHECK(amdt_bidi_geometry_rects(g,(amdt_bidi_display_range){5,6},NULL,0,&count)==AMDT_OK && count==0);
    CHECK(amdt_bidi_geometry_range(g,locate(g,0,AMDT_DISPLAY_AFTER),locate(g,10,AMDT_DISPLAY_BEFORE),&range)==AMDT_OK && range.end==10);
    CHECK(amdt_bidi_geometry_selection(g,locate(g,0,AMDT_DISPLAY_AFTER),locate(g,10,AMDT_DISPLAY_BEFORE),&selection)==AMDT_OK);
    CHECK(amdt_selection_copy(f.doc,&selection,copy,sizeof(copy),&n)==AMDT_OK && n==10 && !memcmp(copy,"AA AA\nאב",10));
    p=locate(wide,3,AMDT_DISPLAY_AFTER);
    CHECK(amdt_bidi_geometry_stop(wide,p.stop)->line==0); /* restore logical caret after width change */
    l=amdt_bidi_geometry_line(g,0);
    CHECK(amdt_bidi_geometry_link_at(g,l->x,l->y+l->height)==AMDT_NONE);
    amdt_bidi_geometry_free(g); amdt_bidi_geometry_free(wide); release(&f);
}
static void unsplittable_and_empty(void)
{
    fixture f=build("office [a](#)́",AMDT_BIDI_LTR);
    amdt_bidi_geometry *g=geometry(&f,600u*64);
    uint32_t i,ligature=0,accent=0;
    validate(&f,g);
    for(i=0;i<amdt_bidi_geometry_cluster_count(g);i++) {
        const amdt_bidi_visual_cluster *c=amdt_bidi_geometry_cluster(g,i);
        if(c->offset==1 && c->length>1) {
            amdt_bidi_selection_rect r; uint32_t count;
            CHECK(amdt_bidi_geometry_find(g,2,AMDT_DISPLAY_AFTER,0)==AMDT_NONE);
            CHECK(amdt_bidi_geometry_find(g,2,AMDT_DISPLAY_BEFORE,0)==AMDT_NONE);
            CHECK(amdt_bidi_geometry_rects(g,(amdt_bidi_display_range){2,3},&r,1,&count)==AMDT_OK &&
                  count==1 && r.x==c->x && r.width==c->width);
            ligature++;
        }
        if(c->offset==7) { CHECK(c->length==3 && c->link==AMDT_NONE); accent++; }
    }
    CHECK(ligature==1 && accent==1);
    amdt_bidi_geometry_free(g); release(&f);
    f=build("[](#)",AMDT_BIDI_LTR); g=geometry(&f,600u*64);
    {
        amdt_bidi_visual_position pos; uint32_t count;
        CHECK(!amdt_bidi_geometry_stop_count(g) && !amdt_bidi_geometry_line_count(g));
        CHECK(amdt_bidi_geometry_caret_at(g,0,0,&pos)==AMDT_INVALID_ARGUMENT);
        CHECK(amdt_bidi_geometry_rects(g,(amdt_bidi_display_range){0,0},NULL,0,&count)==AMDT_OK && !count);
    }
    amdt_bidi_geometry_free(g); release(&f);
    f=build("a\xe2\x80\xa8\xe2\x80\xa8" "b",AMDT_BIDI_LTR);
    g=geometry(&f,600u*64); validate(&f,g);
    {
        const amdt_bidi_visual_line *l=amdt_bidi_geometry_line(g,1);
        amdt_bidi_visual_position pos;
        CHECK(!l->cluster_count && l->stop_count==2 && !l->visible_length);
        CHECK(amdt_bidi_geometry_caret_at(g,0,l->y,&pos)==AMDT_OK &&
              amdt_bidi_geometry_stop(g,pos.stop)->offset==l->offset);
        CHECK(amdt_bidi_geometry_link_at(g,0,l->y)==AMDT_NONE);
    }
    amdt_bidi_geometry_free(g); release(&f);
}
/* Construct a test-only zero-advance face from the reference SFNT. This
 * exercises real shaping/geometry without depending on dotted-circle or
 * default-ignorable decisions in a particular HarfBuzz/font version. */
static uint32_t be16(const unsigned char *p)
{
    return ((uint32_t)p[0]<<8)|p[1];
}
static uint32_t be32(const unsigned char *p)
{
    return (be16(p)<<16)|be16(p+2);
}
static amdt_hb_font *zero_advance_face(void)
{
    unsigned char *buf=NULL;
    size_t n=0;
    uint32_t i,tables,hhea=0,hmtx=0,hmtx_len=0,metrics;
    amdt_hb_font *f=NULL;
    CHECK(read_bytes(regular_path,64u*1024u*1024u,&buf,&n)==AMDT_OK);
    CHECK(n>=12);
    tables=be16(buf+4);
    CHECK(tables<=(n-12)/16);
    for(i=0;i<tables;i++) {
        const unsigned char *t=buf+12+16*i;
        uint32_t off=be32(t+8),len=be32(t+12);
        CHECK(off<=n && len<=n-off);
        if(!memcmp(t,"hhea",4)) { CHECK(len>=36); hhea=off; }
        if(!memcmp(t,"hmtx",4)) { hmtx=off; hmtx_len=len; }
    }
    CHECK(hhea && hmtx);
    metrics=be16(buf+hhea+34);
    CHECK(metrics && metrics<=hmtx_len/4);
    for(i=0;i<metrics;i++) buf[hmtx+4*i]=buf[hmtx+4*i+1]=0;
    CHECK(amdt_hb_font_create(buf,n,0,16,&f)==AMDT_OK);
    free(buf); return f;
}
static void wrong_projection_and_zero_width(void)
{
    fixture f=build("abc",AMDT_BIDI_LTR),other=build("abc",AMDT_BIDI_LTR);
    amdt_bidi_wrapped *w=NULL; amdt_bidi_geometry *g=(amdt_bidi_geometry *)1;
    CHECK(amdt_bidi_wrap_build(f.analysis,&fonts,NULL,&w)==AMDT_OK);
    CHECK(amdt_bidi_geometry_build(w,other.display,&g)==AMDT_INVALID_ARGUMENT && !g);
    amdt_bidi_wrap_free(w); release(&f); release(&other);
    {
        amdt_hb_font *saved=regular,*zero=zero_advance_face();
        const amdt_bidi_visual_cluster *c;
        amdt_bidi_visual_position p;
        uint32_t count;
        regular=zero;
        f=build("[A](#)",AMDT_BIDI_LTR); g=geometry(&f,600u*64);
        validate(&f,g);
        c=amdt_bidi_geometry_cluster(g,0);
        CHECK(c && c->length==1 && c->width==0 && c->link!=AMDT_NONE);
        CHECK(c->left_stop!=c->right_stop);
        CHECK(amdt_bidi_geometry_caret_at(g,0,0,&p)==AMDT_OK);
        CHECK(amdt_bidi_geometry_link_at(g,0,0)==AMDT_NONE);
        CHECK(amdt_bidi_geometry_rects(g,(amdt_bidi_display_range){0,1},NULL,0,&count)==AMDT_OK && !count);
        amdt_bidi_geometry_free(g); release(&f);
        regular=saved; amdt_hb_font_free(zero);
    }
}
static void cairo_selection_and_hits(void)
{
    fixture f=build("AROS [שלום](#) Markdown  \nمرحبا AROS 123",AMDT_BIDI_LTR);
    amdt_cairo_bidi_scope *scope=NULL,*narrow=NULL;
    const amdt_bidi_geometry *g;
    amdt_cairo_bitmap *plain=NULL,*selected=NULL,*repeat=NULL,*cursor=NULL;
    amdt_bidi_visual_position a,b,p;
    amdt_bidi_display_range range={0,7};
    amdt_cairo_bidi_scope_render_options options={&range,NULL};
    amdt_bidi_selection_rect rects[8];
    uint32_t i,x,y,count,changed=0,changed_outside=0,cursor_changed=0,w=300,h=112;
    size_t stride,rs;
    const unsigned char *pixels,*again;
    CHECK(amdt_cairo_bidi_scope_build(f.analysis,&cairo_fonts.fonts,w,NULL,&scope)==AMDT_OK);
    CHECK(amdt_cairo_bidi_scope_build(f.analysis,&cairo_fonts.fonts,100,NULL,&narrow)==AMDT_OK);
    g=amdt_cairo_bidi_scope_geometry(scope);
    CHECK(amdt_cairo_bidi_scope_statistics(narrow).lines>amdt_cairo_bidi_scope_statistics(scope).lines);
    /* Hit the exact visual link boxes in viewport coordinates. */
    for(i=0;i<amdt_bidi_geometry_cluster_count(g);i++) {
        const amdt_bidi_visual_cluster *c=amdt_bidi_geometry_cluster(g,i);
        const amdt_bidi_visual_line *l=amdt_bidi_geometry_line(g,c->line);
        if(c->link!=AMDT_NONE && c->width>=128) {
            int32_t px=(int32_t)((c->x+c->width/2)/64)+12,py=(int32_t)((l->y+l->height/2)/64)+12;
            CHECK(amdt_cairo_bidi_scope_link_at(scope,h,px,py)==c->link);
            CHECK(amdt_cairo_bidi_scope_caret_at(scope,px,py,&p)==AMDT_OK);
        }
    }
    CHECK(amdt_cairo_bidi_scope_link_at(scope,h,-1,20)==AMDT_NONE);
    CHECK(amdt_cairo_bidi_scope_link_at(scope,1,20,20)==AMDT_NONE);
    a=locate(g,0,AMDT_DISPLAY_AFTER); b=locate(g,7,AMDT_DISPLAY_BEFORE);
    CHECK(amdt_bidi_geometry_range(g,a,b,&range)==AMDT_OK && range.end==7);
    CHECK(amdt_bidi_geometry_rects(g,range,rects,8,&count)==AMDT_OK && count==2);
    CHECK(amdt_bidi_geometry_find(amdt_cairo_bidi_scope_geometry(narrow),7,AMDT_DISPLAY_BEFORE,0)!=AMDT_NONE);
    /* Retained plans do not need analysis alive to repaint or hit; the
     * source display and font objects must remain alive. */
    amdt_bidi_shape_analysis_free(f.analysis); f.analysis=NULL;
    CHECK(amdt_cairo_bidi_scope_render(scope,h,NULL,&plain)==AMDT_OK);
    CHECK(amdt_cairo_bidi_scope_render(scope,h,&options,&selected)==AMDT_OK);
    CHECK(amdt_cairo_bidi_scope_render(scope,h,&options,&repeat)==AMDT_OK);
    pixels=amdt_cairo_bitmap_data(selected,&stride); again=amdt_cairo_bitmap_data(repeat,&rs);
    CHECK(pixels && again && stride==rs && !memcmp(pixels,again,stride*h));
    for(y=0;y<h;y++) for(x=0;x<w;x++) {
        uint32_t plain_pixel,selected_pixel;
        CHECK(amdt_cairo_bitmap_pixel(plain,x,y,&plain_pixel)==AMDT_OK);
        CHECK(amdt_cairo_bitmap_pixel(selected,x,y,&selected_pixel)==AMDT_OK);
        if(plain_pixel!=selected_pixel) {
            int inside=0;
            changed++;
            for(i=0;i<count;i++) {
                int64_t left=12*64+(int64_t)rects[i].x,top=12*64+(int64_t)rects[i].y;
                if((int64_t)x*64<left+rects[i].width && (int64_t)(x+1)*64>left &&
                   (int64_t)y*64<top+rects[i].height && (int64_t)(y+1)*64>top) inside=1;
            }
            if(!inside) changed_outside++;
        }
    }
    CHECK(changed>100 && changed_outside==0);
    options.caret=&b;
    CHECK(amdt_cairo_bidi_scope_render(scope,h,&options,&cursor)==AMDT_OK);
    for(y=0;y<h;y++) for(x=0;x<w;x++) {
        uint32_t q,r;
        CHECK(amdt_cairo_bitmap_pixel(selected,x,y,&q)==AMDT_OK && amdt_cairo_bitmap_pixel(cursor,x,y,&r)==AMDT_OK);
        if(q!=r) cursor_changed++;
    }
    CHECK(cursor_changed>0);
    CHECK(amdt_cairo_bitmap_png(cursor,png_path)==AMDT_OK);
    printf("  retained Cairo scope: %u selection pixels, %u caret pixels, zero changes outside selection boxes\n",changed,cursor_changed);
    amdt_cairo_bitmap_free(plain); amdt_cairo_bitmap_free(selected); amdt_cairo_bitmap_free(repeat);
    amdt_cairo_bitmap_free(cursor); amdt_cairo_bidi_scope_free(narrow); amdt_cairo_bidi_scope_free(scope); release(&f);
}
int main(int argc,char **argv)
{
    unsigned groups=0; char path[4096];
    CHECK(argc==4); png_path=argv[3];
    CHECK(snprintf(regular_path,sizeof(regular_path),"%s/DejaVuSans.ttf",argv[1])>0);
    regular=load_hb(regular_path);
    CHECK(snprintf(path,sizeof(path),"%s/DejaVuSans-Bold.ttf",argv[1])>0);
    bold=load_hb(path); cjk=load_hb(argv[2]);
    CHECK(host_fonts_load(argv[1],&cairo_fonts)==AMDT_OK);
    RUN(discontiguous_drag_and_link); RUN(dual_affinity_and_traversal); RUN(hidden_bytes_and_reflow);
    RUN(unsplittable_and_empty); RUN(wrong_projection_and_zero_width); RUN(cairo_selection_and_hits);
    host_fonts_free(&cairo_fonts); amdt_hb_font_free(cjk); amdt_hb_font_free(bold); amdt_hb_font_free(regular);
    printf("%u bidi geometry/interaction groups passed\n",groups);
    return 0;
}
