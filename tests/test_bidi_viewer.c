#include "amdt_viewer_bidi.h"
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
static amdt_viewer *viewer(const amdt_document *d,uint32_t w,uint32_t h,const amdt_bidi_page_options *o)
{
    amdt_viewer *v=NULL; OK(amdt_viewer_create_bidi(d,&fonts.fonts,w,h,o,&v)); CHECK(v && !amdt_viewer_page(v)); return v;
}
static amdt_viewer_state state(amdt_viewer *v)
{ amdt_viewer_state s; OK(amdt_viewer_state_get(v,&s)); return s; }
static uint32_t node(const amdt_document *d,amdt_kind kind,const char *target)
{
    uint32_t i;
    for(i=0;i<amdt_node_count(d);i++) {
        const amdt_node *n=amdt_get_node(d,i);
        amdt_view t;
        if(n->kind!=kind) continue;
        if(!target) return i;
        t=amdt_string(d,n->target);
        if(t.length==strlen(target) && !memcmp(t.data,target,t.length)) return i;
    }
    CHECK(0); return AMDT_NONE;
}
static void hit_point(amdt_viewer *v,uint32_t id,int32_t *x,int32_t *y)
{
    const amdt_cairo_bidi_page *p=amdt_viewer_bidi_page(v);
    amdt_viewer_state s=state(v);
    uint32_t i,j,px=0,py=0;
    int found=0;
    for(i=0;i<amdt_cairo_bidi_page_count(p) && !found;i++) {
        const amdt_bidi_page_box *b=amdt_cairo_bidi_page_box(p,i);
        if(b->literal && b->block==id) {
            const amdt_line *l=amdt_layout_line(b->literal,0);
            CHECK(l && (l->flags&AMDT_LINE_CODE_HEADER));
            px=b->x+(l->x+l->width-l->action_width/2)/64;
            py=b->y+(l->y+l->ascent/2)/64; found=1;
        }
        if(!b->geometry) continue;
        for(j=0;j<amdt_bidi_geometry_cluster_count(b->geometry);j++) {
            const amdt_bidi_visual_cluster *c=amdt_bidi_geometry_cluster(b->geometry,j);
            if(c->link==id && c->width>=128) {
                const amdt_bidi_visual_line *l=amdt_bidi_geometry_line(b->geometry,c->line);
                px=b->x+(c->x+c->width/2)/64; py=b->y+(l->y+l->height/2)/64;
                found=1; break;
            }
        }
    }
    CHECK(found);
    if(px<s.scroll_x || px>=s.scroll_x+s.width || py<s.scroll_y || py>=s.scroll_y+s.height) {
        OK(amdt_viewer_scroll(v,px>s.width/2?px-s.width/2:0,py>s.height/2?py-s.height/2:0)); s=state(v);
    }
    CHECK(px>=s.scroll_x && py>=s.scroll_y && px<s.scroll_x+s.width && py<s.scroll_y+s.height);
    *x=(int32_t)(px-s.scroll_x); *y=(int32_t)(py-s.scroll_y);
    CHECK(amdt_cairo_bidi_page_action_at(p,s.width,s.height,*x,*y,s.scroll_x,s.scroll_y).node==id);
}
static void gestures_and_actions(void)
{
    amdt_document *d=parse("[שלום destination](#destino) [web](https://example.org) [bad](javascript:foo) [other](other.md) [missing](#missing)\n\nA paragraph of text.\n\n~~~c\nint\tx=42;\n~~~\n\n## Destino\n\nEnd.\n");
    amdt_viewer *v=viewer(d,340,110,NULL),*other=viewer(d,340,110,NULL);
    amdt_viewer_event e; int32_t x,y; size_t n; char buf[128];
    uint32_t dest=node(d,AMDT_LINK,"#destino"),code=node(d,AMDT_CODE_BLOCK,NULL);
    hit_point(v,dest,&x,&y);
    OK(amdt_viewer_up(v,x,y,&e)); CHECK(e.action.kind==AMDT_ACTION_NONE);
    OK(amdt_viewer_down(v,x,y)); OK(amdt_viewer_move(v,x+4,y)); OK(amdt_viewer_move(v,x,y));
    OK(amdt_viewer_up(v,x,y,&e)); CHECK(e.action.kind==AMDT_ACTION_NONE && !state(v).can_back);
    OK(amdt_viewer_down(v,x,y)); OK(amdt_viewer_up(v,x+24,y+10,&e));
    CHECK(e.action.kind==AMDT_ACTION_NONE && amdt_viewer_selection(v));
    OK(amdt_viewer_copy_selection(v,buf,sizeof(buf),&n)); CHECK(n>0 && !amdt_viewer_selection(other));
    OK(amdt_viewer_down(v,x,y)); amdt_viewer_cancel(v); OK(amdt_viewer_up(v,x,y,&e)); CHECK(!e.action.kind);
    OK(amdt_viewer_down(v,x,y)); OK(amdt_viewer_up(v,x,y,&e));
    CHECK(e.action.node==dest && e.navigation.kind==AMDT_NAV_ANCHOR && state(v).can_back && state(v).scroll_y);
    CHECK(!state(other).can_back && !state(other).scroll_y);
    CHECK(amdt_viewer_back(v) && !state(v).scroll_y && amdt_viewer_forward(v));
    hit_point(v,code,&x,&y);
    OK(amdt_viewer_selection_set(v,NULL));
    OK(amdt_viewer_down(v,x,y)); OK(amdt_viewer_move(v,x-10,y)); OK(amdt_viewer_up(v,x,y,&e));
    CHECK(!e.action.kind && !amdt_viewer_selection(v));
    OK(amdt_viewer_down(v,x,y)); OK(amdt_viewer_up(v,x,y,&e));
    CHECK(e.action.kind==AMDT_ACTION_COPY_CODE);
    OK(amdt_action_copy_code(d,e.action,buf,sizeof(buf),&n)); CHECK(!strcmp(buf,"int\tx=42;\n") && n==strlen(buf));
    {
        const char *targets[]={"https://example.org","javascript:foo","other.md","#missing"};
        amdt_viewer_state before=state(v); unsigned i;
        for(i=0;i<4;i++) {
            OK(amdt_viewer_activate(v,node(d,AMDT_LINK,targets[i]),&e)); CHECK(e.action.kind==AMDT_ACTION_LINK && e.navigation.kind!=AMDT_NAV_ANCHOR);
            CHECK(state(v).scroll_y==before.scroll_y && state(v).can_back==before.can_back);
        }
    }
    amdt_viewer_free(other); amdt_viewer_free(v); amdt_free(d);
}
static void word_selection(void)
{
    amdt_document *d=parse("Um documento [projeto destino](#x), caf\xc3\xa9. שלום\n");
    amdt_viewer *v=viewer(d,400,110,NULL);
    const char *words[]={"documento","projeto","caf\xc3\xa9","שלום"};
    const amdt_bidi_page_box *b=amdt_cairo_bidi_page_box(amdt_viewer_bidi_page(v),0);
    int32_t x,y=(int32_t)(b->y+b->height/2); unsigned i,seen=0; char buf[64]; size_t n;
    for(x=0;x<400;x++) {
        OK(amdt_viewer_bidi_select_word(v,x,y));
        if(!amdt_viewer_selection(v)) continue;
        OK(amdt_viewer_copy_selection(v,buf,sizeof(buf),&n));
        CHECK(!strpbrk(buf," ,."));
        for(i=0;i<4;i++) if(!strcmp(buf,words[i])) seen|=1u<<i;
    }
    CHECK(seen==15); OK(amdt_viewer_bidi_select_word(v,-1,y)); CHECK(!amdt_viewer_selection(v));
    amdt_viewer_free(v); amdt_free(d);
}
static amdt_bidi_page_position find(const amdt_cairo_bidi_page *p,uint32_t scope,uint32_t offset,amdt_display_affinity affinity)
{
    const amdt_bidi_page_box *b=amdt_cairo_bidi_page_box(p,scope);
    amdt_bidi_page_position pos;
    OK(amdt_cairo_bidi_page_find(p,b->block,b->group,offset,affinity,&pos)); return pos;
}
static void position_point(const amdt_cairo_bidi_page *p,amdt_bidi_page_position pos,int32_t *x,int32_t *y)
{
    amdt_bidi_page_caret_rect r;
    OK(amdt_cairo_bidi_page_caret_rect(p,pos,&r)); *x=(int32_t)r.x; *y=(int32_t)(r.y+r.height/2);
}
static void drag_reflow_and_render(void)
{
    amdt_document *d=parse("ABC אבג DEF\n\n~~~c\nint\tx = 42;\n\n~~~\n\nمرحبا AROS\n");
    amdt_viewer *v=viewer(d,320,270,NULL);
    const amdt_cairo_bidi_page *p=amdt_viewer_bidi_page(v);
    amdt_bidi_page_position a=find(p,0,0,AMDT_DISPLAY_AFTER),b,got,ha,hb;
    const amdt_bidi_page_box *box=amdt_cairo_bidi_page_box(p,1);
    uint32_t leaf=amdt_get_node(d,box->block)->first_child,x,y;
    amdt_caret before,after;
    int32_t ax,ay,bx,by; amdt_viewer_event e; amdt_selection expected;
    char copy[256],saved[256]; size_t n,m; amdt_cairo_bitmap *im=NULL,*ref=NULL;
    OK(amdt_cairo_bidi_page_find_semantic(p,(amdt_caret){leaf,4},AMDT_DISPLAY_BEFORE,&b));
    position_point(p,a,&ax,&ay); position_point(p,b,&bx,&by);
    OK(amdt_cairo_bidi_page_caret_at(p,ax,ay,0,0,&ha)); OK(amdt_cairo_bidi_page_caret_at(p,bx,by,0,0,&hb));
    OK(amdt_cairo_bidi_page_selection(p,hb,ha,&expected));
    OK(amdt_viewer_down(v,bx,by)); OK(amdt_viewer_move(v,ax,ay)); OK(amdt_viewer_up(v,ax,ay,&e));
    CHECK(!e.action.kind && amdt_viewer_selection(v));
    OK(amdt_viewer_copy_selection(v,saved,sizeof(saved),&n));
    OK(amdt_selection_copy(d,&expected,copy,sizeof(copy),&m));
    CHECK(n==m && !memcmp(copy,saved,n) && strstr(saved,"ABC אבג DEF\nint\t"));
    OK(amdt_viewer_bidi_caret_get(v,&got)); OK(amdt_cairo_bidi_page_semantic(p,got,&before));
    OK(amdt_viewer_down(v,ax,ay)); OK(amdt_viewer_resize(v,180,270)); p=amdt_viewer_bidi_page(v);
    OK(amdt_viewer_up(v,ax,ay,&e)); CHECK(!e.action.kind);
    OK(amdt_viewer_bidi_caret_get(v,&a)); OK(amdt_cairo_bidi_page_semantic(p,a,&after));
    CHECK(before.node==after.node && before.offset==after.offset && a.position.affinity==got.position.affinity);
    OK(amdt_viewer_copy_selection(v,copy,sizeof(copy),&m)); CHECK(n==m && !memcmp(copy,saved,n));
    {
        amdt_bidi_page_render_options o={amdt_viewer_selection(v),&a,1,0};
        amdt_viewer_state s=state(v);
        OK(amdt_viewer_render(v,1,&im)); OK(amdt_cairo_bidi_page_render_ex(p,s.width,s.height,s.scroll_x,s.scroll_y,&o,&ref));
        for(y=0;y<s.height;y++) for(x=0;x<s.width;x++) {
            uint32_t u,w; OK(amdt_cairo_bitmap_pixel(im,x,y,&u)); OK(amdt_cairo_bitmap_pixel(ref,x,y,&w)); CHECK(u==w);
        }
        amdt_cairo_bitmap_free(im); amdt_cairo_bitmap_free(ref);
    }
    OK(amdt_viewer_resize(v,320,270)); OK(amdt_viewer_render(v,1,&im)); OK(amdt_cairo_bitmap_png(im,png_path));
    amdt_cairo_bitmap_free(im);
    OK(amdt_viewer_down(v,ax,ay)); OK(amdt_viewer_up(v,ax,ay,&e));
    CHECK(!amdt_viewer_selection(v)); OK(amdt_viewer_bidi_caret_get(v,&a));
    /* The same logical boundary has two different visual positions. */
    p=amdt_viewer_bidi_page(v);
    a=find(p,0,4,AMDT_DISPLAY_BEFORE); b=find(p,0,4,AMDT_DISPLAY_AFTER);
    OK(amdt_cairo_bidi_page_semantic(p,a,&before));
    OK(amdt_cairo_bidi_page_semantic(p,b,&after));
    CHECK(before.node==after.node && before.offset==after.offset);
    position_point(p,a,&ax,&ay); position_point(p,b,&bx,&by);
    CHECK(ax!=bx && ay==by);
    OK(amdt_viewer_bidi_caret_set(v,before,AMDT_DISPLAY_BEFORE));
    OK(amdt_viewer_bidi_caret_get(v,&got)); CHECK(got.scope==a.scope && got.position.stop==a.position.stop);
    OK(amdt_viewer_bidi_caret_set(v,after,AMDT_DISPLAY_AFTER));
    OK(amdt_viewer_bidi_caret_get(v,&got)); CHECK(got.scope==b.scope && got.position.stop==b.position.stop);
    CHECK(!amdt_viewer_selection(v));
    printf("  reverse drag, %zu exact logical bytes, same semantic affinity after reflow, viewport pixel equality\n",n);
    amdt_viewer_free(v); amdt_free(d);
}
static int cancel(void *ctx) { return *(int *)ctx; }
static void history_and_atomic_resize(void)
{
    amdt_document *d=parse("[one](#one) [two](#two) [top](#)\n\nLong text to wrap with words and more words and more words and more words.\n\n## One\n\n~~~c\n012345678901234567890123456789012345678901234567890123456789\n~~~\n\n## Two\n\nSome text\n");
    int stop=0; amdt_bidi_page_options o; amdt_viewer *v;
    const amdt_cairo_bidi_page *old; amdt_viewer_event e; amdt_viewer_state s;
    uint32_t one=node(d,AMDT_LINK,"#one"),two=node(d,AMDT_LINK,"#two"),i,steps=0,y1,y2;
    int32_t x,y;
    amdt_bidi_page_options_init(&o); o.cancel=cancel; o.cancel_context=&stop;
    v=viewer(d,260,65,&o); old=amdt_viewer_bidi_page(v);
    hit_point(v,one,&x,&y); OK(amdt_viewer_down(v,x,y)); stop=1;
    CHECK(amdt_viewer_resize(v,140,65)==AMDT_CANCELLED && amdt_viewer_bidi_page(v)==old && state(v).width==260);
    stop=0; OK(amdt_viewer_up(v,x,y,&e)); CHECK(e.navigation.kind==AMDT_NAV_ANCHOR && state(v).can_back);
    y1=state(v).scroll_y; OK(amdt_viewer_resize(v,140,65)); y2=state(v).scroll_y; CHECK(y2>y1);
    CHECK(state(v).max_x>0); OK(amdt_viewer_scroll(v,UINT32_MAX,UINT32_MAX)); s=state(v);
    CHECK(s.scroll_x==s.max_x && s.scroll_y==s.max_y);
    for(i=0;i<AMDT_VIEWER_HISTORY_LIMIT+10;i++) OK(amdt_viewer_activate(v,i%2?one:two,&e));
    while(amdt_viewer_back(v)) steps++;
    CHECK(steps==AMDT_VIEWER_HISTORY_LIMIT-1); steps=0;
    while(amdt_viewer_forward(v)) steps++;
    CHECK(steps==AMDT_VIEWER_HISTORY_LIMIT-1);
    CHECK(amdt_viewer_back(v)); OK(amdt_viewer_activate(v,node(d,AMDT_LINK,"#"),&e));
    CHECK(!state(v).can_forward && !state(v).scroll_y);
    old=amdt_viewer_bidi_page(v); OK(amdt_viewer_resize(v,140,90)); CHECK(amdt_viewer_bidi_page(v)==old);
    CHECK(amdt_viewer_resize(v,0,90)==AMDT_INVALID_ARGUMENT && state(v).width==140);
    printf("  cancelled width reflow retains live press; anchor Y %u -> %u; %u history steps\n",y1,y2,steps);
    amdt_viewer_free(v); amdt_free(d);
}
static int same_stop(amdt_bidi_page_position a,amdt_bidi_page_position b)
{ return a.scope==b.scope && a.position.stop==b.position.stop; }
static void visual_keyboard_select_all(void)
{
    amdt_document *d=parse("שלום\n\n~~~c\nint\tx=42;\n~~~\n\nאבג\n"),*empty=parse("");
    amdt_viewer *v=viewer(d,110,50,NULL),*e=viewer(empty,110,50,NULL);
    const amdt_cairo_bidi_page *p=amdt_viewer_bidi_page(v);
    amdt_bidi_page_position cur,next,actual,first,last;
    amdt_bidi_page_caret_rect r; amdt_viewer_state s; size_t n; char copy[128]; unsigned steps=0,back=0;
    OK(amdt_cairo_bidi_page_edge(p,0,&first)); OK(amdt_cairo_bidi_page_edge(p,1,&last));
    OK(amdt_viewer_bidi_step(v,1,0)); OK(amdt_viewer_bidi_caret_get(v,&cur)); CHECK(same_stop(cur,first));
    while(amdt_cairo_bidi_page_step(p,cur,1,&next)==AMDT_OK) {
        OK(amdt_viewer_bidi_step(v,1,1)); OK(amdt_viewer_bidi_caret_get(v,&actual)); CHECK(same_stop(actual,next));
        OK(amdt_cairo_bidi_page_caret_rect(p,actual,&r)); s=state(v);
        CHECK(r.x>=s.scroll_x && r.x<s.scroll_x+s.width && r.y>=s.scroll_y && r.y<s.scroll_y+s.height);
        CHECK(!s.can_back); cur=next; steps++; CHECK(steps<200);
    }
    CHECK(steps>12 && same_stop(cur,last));
    OK(amdt_viewer_bidi_step(v,1,1)); OK(amdt_viewer_bidi_caret_get(v,&actual)); CHECK(same_stop(actual,last));
    while(amdt_cairo_bidi_page_step(p,cur,-1,&next)==AMDT_OK) {
        OK(amdt_viewer_bidi_step(v,-1,1)); OK(amdt_viewer_bidi_caret_get(v,&actual)); CHECK(same_stop(actual,next)); cur=next; back++;
    }
    CHECK(back==steps && !amdt_viewer_selection(v));
    OK(amdt_viewer_bidi_select_all(v)); OK(amdt_viewer_copy_selection(v,copy,sizeof(copy),&n));
    CHECK(!strcmp(copy,"שלום\nint\tx=42;\n\nאבג"));
    CHECK(amdt_viewer_bidi_caret_get(v,&actual)==AMDT_INVALID_ARGUMENT);
    CHECK(amdt_viewer_bidi_step(e,1,0)==AMDT_INVALID_ARGUMENT && amdt_viewer_bidi_select_all(e)==AMDT_INVALID_ARGUMENT);
    printf("  %u visual stops each direction, logical select-all %zu bytes, no history push\n",steps+1,n);
    amdt_viewer_free(e); amdt_viewer_free(v); amdt_free(empty); amdt_free(d);
}
static void coexistence(void)
{
    amdt_document *d=parse("Plain text\n\n~~~\nabc\n~~~\n");
    amdt_viewer *a=NULL,*b=viewer(d,160,80,NULL); amdt_cairo_bitmap *im=NULL;
    OK(amdt_viewer_create(d,&fonts.fonts,160,80,&a)); CHECK(amdt_viewer_page(a) && !amdt_viewer_bidi_page(a));
    CHECK(amdt_viewer_bidi_step(a,1,0)==AMDT_INVALID_ARGUMENT);
    OK(amdt_viewer_render(a,1,&im)); amdt_cairo_bitmap_free(im);
    OK(amdt_viewer_render(b,1,&im)); amdt_cairo_bitmap_free(im);
    amdt_viewer_free(a); amdt_viewer_free(b); amdt_free(d);
}
typedef struct { amdt_bidi_page_position pos; uint32_t x,y; } test_stop;
static uint32_t gap(uint32_t a,uint32_t b) { return a>b?a-b:b-a; }
/* Independent exhaustive oracle, intentionally not the implementation's
 * per-scope binary search. Select the closest nonempty column per row,
 * then scan every retained stop with an eligible physical line top. */
static void vertical_geometry_oracle(void)
{
    amdt_document *d=parse("ABC אבג DEF long words ארוך mixed text around a link [שלום](#end) and wrap.\n\n~~~c\nint\tx=42;\n\nreturn x; // שלום \xE2\x80\xAE" "B\n~~~\n\n| Left | Right |\n| --- | ---: |\n| A long sentence with many words and many lines | שלום |\n| next | another right phrase |\n| | last |\n\n## End\n\nمرحبا AROS\n");
    amdt_viewer *v=viewer(d,205,85,NULL);
    const amdt_cairo_bidi_page *p=amdt_viewer_bidi_page(v);
    test_stop stops[512]; unsigned count=0,i,j,k,checks=0;
    amdt_bidi_page_position pos,next;
    OK(amdt_cairo_bidi_page_edge(p,0,&pos));
    do {
        CHECK(count<sizeof(stops)/sizeof(stops[0]));
        stops[count].pos=pos; OK(amdt_cairo_bidi_page_caret_point(p,pos,&stops[count].x,&stops[count].y));
        if(count && stops[count-1].pos.scope==pos.scope) {
            CHECK(stops[count-1].y<=stops[count].y);
            if(stops[count-1].y==stops[count].y) CHECK(stops[count-1].x<=stops[count].x);
        }
        count++;
        if(amdt_cairo_bidi_page_step(p,pos,1,&next)!=AMDT_OK) break;
        pos=next;
    } while(1);
    CHECK(count>100);
    for(k=0;k<4;k++) {
        for(i=0;i<count;i++) {
            uint32_t goal=k==0?stops[i].x:k==1?0:k==2?101*64u:amdt_cairo_bidi_page_width(p)*64u;
            unsigned allowed[512]={0}; int dir;
            for(j=0;j<count;j++) {
                const amdt_bidi_page_box *b=amdt_cairo_bidi_page_box(p,stops[j].pos.scope);
                unsigned q,best=stops[j].pos.scope; uint32_t bd=UINT32_MAX;
                if(!b->cell_width) { allowed[j]=1; continue; }
                /* Independent exhaustive search for this row's eligible
                 * cell. Ignore empty cells because they have no stops. */
                for(q=0;q<count;q++) {
                    const amdt_bidi_page_box *c=amdt_cairo_bidi_page_box(p,stops[q].pos.scope);
                    uint32_t start,end,dist;
                    if(!c->cell_width || c->cell_y!=b->cell_y) continue;
                    start=c->cell_x*64; end=(c->cell_x+c->cell_width)*64-1;
                    dist=goal<start?start-goal:goal>end?goal-end:0;
                    if(dist<bd) { bd=dist; best=stops[q].pos.scope; }
                }
                allowed[j]=best==stops[j].pos.scope;
            }
            for(dir=-1;dir<=1;dir+=2) {
                unsigned best=UINT32_MAX;
                uint32_t dy=UINT32_MAX,dx=UINT32_MAX,bx=0;
                amdt_status status;
                for(j=0;j<count;j++) {
                    uint32_t vd,hd;
                    if(!allowed[j] || (dir>0?stops[j].y<=stops[i].y:stops[j].y>=stops[i].y)) continue;
                    vd=gap(stops[i].y,stops[j].y); hd=gap(goal,stops[j].x);
                    if(vd<dy || (vd==dy && (hd<dx || (hd==dx && stops[j].x>bx)))) {
                        dy=vd; dx=hd; bx=stops[j].x; best=j;
                    }
                }
                status=amdt_cairo_bidi_page_vertical(p,stops[i].pos,dir,goal,&next);
                if(best==UINT32_MAX) CHECK(status==AMDT_INVALID_ARGUMENT);
                else { CHECK(status==AMDT_OK); CHECK(same_stop(stops[best].pos,next)); }
                checks++;
            }
        }
    }
    CHECK(amdt_cairo_bidi_page_vertical(p,stops[0].pos,0,0,&next)==AMDT_INVALID_ARGUMENT);
    CHECK(amdt_cairo_bidi_page_vertical(p,stops[0].pos,1,UINT32_MAX,&next)==AMDT_INVALID_ARGUMENT);
    printf("  %u vertical queries matched exhaustive scan across %u mixed stops including wrapped table cells\n",checks,count);
    amdt_viewer_free(v); amdt_free(d);
}
static void vertical_preferred_x(void)
{
    const char *md="01234567890123456789\n\n~~~c\nx\n\n~~~\n\n01234567890123456789\n";
    amdt_document *d=parse(md),*empty=parse("");
    int stop=0; amdt_bidi_page_options o; amdt_viewer *v,*e=viewer(empty,250,60,NULL);
    const amdt_cairo_bidi_page *p;
    amdt_bidi_page_position start,cur,end,before;
    amdt_caret semantic;
    uint32_t x,y,goal,old_y; int i;
    char copied[256]; size_t n;
    amdt_bidi_page_options_init(&o); o.cancel=cancel; o.cancel_context=&stop;
    v=viewer(d,250,60,&o); p=amdt_viewer_bidi_page(v);
    start=find(p,0,15,AMDT_DISPLAY_AFTER);
    OK(amdt_cairo_bidi_page_semantic(p,start,&semantic));
    OK(amdt_cairo_bidi_page_caret_point(p,start,&goal,&old_y));
    OK(amdt_viewer_bidi_caret_set(v,semantic,start.position.affinity));
    OK(amdt_viewer_bidi_vertical(v,1,1)); OK(amdt_viewer_bidi_caret_get(v,&cur));
    OK(amdt_cairo_bidi_page_caret_point(p,cur,&x,&y)); CHECK(cur.scope==1 && x<goal && y>old_y);
    before=cur; stop=1;
    CHECK(amdt_viewer_resize(v,240,60)==AMDT_CANCELLED);
    stop=0; OK(amdt_viewer_bidi_caret_get(v,&cur)); CHECK(same_stop(cur,before));
    for(i=0;i<2;i++) { OK(amdt_viewer_bidi_vertical(v,1,1)); OK(amdt_viewer_bidi_caret_get(v,&cur)); }
    end=cur;
    OK(amdt_cairo_bidi_page_caret_point(p,end,&x,&y)); CHECK(end.scope==2 && x==goal && state(v).scroll_y>0);
    OK(amdt_viewer_copy_selection(v,copied,sizeof(copied),&n)); CHECK(strstr(copied,"x\n\n") && n>20);
    CHECK(!state(v).can_back);
    OK(amdt_viewer_bidi_vertical(v,1,1)); OK(amdt_viewer_bidi_caret_get(v,&cur)); CHECK(same_stop(cur,end));
    for(i=0;i<3;i++) OK(amdt_viewer_bidi_vertical(v,-1,1));
    OK(amdt_viewer_bidi_caret_get(v,&cur)); CHECK(same_stop(cur,start) && !amdt_viewer_selection(v));
    /* Successful width change recomputes the goal from the remapped short
     * line, rather than retaining a coordinate from obsolete geometry. */
    OK(amdt_viewer_bidi_vertical(v,1,0)); OK(amdt_viewer_resize(v,240,60)); p=amdt_viewer_bidi_page(v);
    OK(amdt_viewer_bidi_caret_get(v,&cur)); OK(amdt_cairo_bidi_page_caret_point(p,cur,&x,&y)); CHECK(x<goal);
    OK(amdt_viewer_bidi_vertical(v,1,0)); OK(amdt_viewer_bidi_vertical(v,1,0));
    OK(amdt_viewer_bidi_caret_get(v,&cur)); OK(amdt_cairo_bidi_page_caret_point(p,cur,&x,&y)); CHECK(cur.scope==2 && x<goal);
    /* A horizontal move after stepping to the short line resets the
     * saved preferred X even if the next vertical move is still nearby. */
    OK(amdt_viewer_bidi_caret_set(v,semantic,start.position.affinity));
    OK(amdt_viewer_bidi_vertical(v,1,0)); OK(amdt_viewer_bidi_step(v,-1,0));
    OK(amdt_viewer_bidi_caret_get(v,&cur)); CHECK(cur.scope==1);
    OK(amdt_viewer_bidi_vertical(v,1,0)); OK(amdt_viewer_bidi_vertical(v,1,0));
    OK(amdt_viewer_bidi_caret_get(v,&cur)); OK(amdt_cairo_bidi_page_caret_point(p,cur,&x,&y)); CHECK(cur.scope==2 && x<goal);
    CHECK(amdt_viewer_bidi_vertical(e,1,0)==AMDT_INVALID_ARGUMENT);
    CHECK(amdt_viewer_bidi_vertical(v,7,0)==AMDT_INVALID_ARGUMENT);
    printf("  preferred X %u/64 px restored after short and blank code lines; failed reflow retains goal, successful reflow resets it\n",goal);
    amdt_viewer_free(e); amdt_viewer_free(v); amdt_free(empty); amdt_free(d);
}
static void drag_scroll_ticks(void)
{
    amdt_document *d=parse("[Link](#end) start\n\n~~~c\nint\tx = 42; // very long line 012345678901234567890123456789012345678901234567890123456789\nnext line\n~~~\n\nMore text for selection.\n\n## End\n\nLast paragraph with more text.\n");
    unsigned mode;
    for(mode=0;mode<2;mode++) {
        amdt_viewer *v=NULL; amdt_viewer_event e;
        amdt_viewer_state s,before;
        char copy[512]; size_t n=0; unsigned steps=0;
        int32_t x=14,y=20;
        if(mode) v=viewer(d,125,60,NULL);
        else OK(amdt_viewer_create(d,&fonts.fonts,125,60,&v));
        s=state(v); CHECK(s.max_x>0 && s.max_y>0);
        OK(amdt_viewer_drag_scroll(v,INT32_MAX,INT32_MAX)); CHECK(!state(v).scroll_y && !state(v).scroll_x);
        if(mode) hit_point(v,node(d,AMDT_LINK,"#end"),&x,&y);
        OK(amdt_viewer_down(v,x,y));
        OK(amdt_viewer_drag_scroll(v,x,y)); CHECK(!state(v).scroll_y && !state(v).scroll_x);
        OK(amdt_viewer_move(v,x,INT32_MAX)); CHECK(!state(v).scroll_y); /* pointer event only */
        OK(amdt_viewer_drag_scroll(v,x,(int32_t)s.height)); CHECK(state(v).scroll_y==1 && !state(v).scroll_x);
        do {
            before=state(v);
            OK(amdt_viewer_drag_scroll(v,INT32_MAX,INT32_MAX)); s=state(v);
            CHECK(s.scroll_x>=before.scroll_x && s.scroll_x-before.scroll_x<=AMDT_VIEWER_DRAG_SCROLL_MAX);
            CHECK(s.scroll_y>=before.scroll_y && s.scroll_y-before.scroll_y<=AMDT_VIEWER_DRAG_SCROLL_MAX);
            CHECK(!s.can_back && !s.can_forward);
            CHECK(++steps<100);
        } while(s.scroll_x<s.max_x || s.scroll_y<s.max_y);
        OK(amdt_viewer_copy_selection(v,copy,sizeof(copy),&n));
        CHECK(strstr(copy,"int\tx = 42;") && strstr(copy,"Last paragraph"));
        /* Saturation is stable; reverse the same gesture up to the start. */
        before=state(v); OK(amdt_viewer_drag_scroll(v,INT32_MAX,INT32_MAX)); s=state(v);
        CHECK(s.scroll_x==before.scroll_x && s.scroll_y==before.scroll_y);
        do {
            OK(amdt_viewer_drag_scroll(v,INT32_MIN,INT32_MIN)); s=state(v);
            CHECK(++steps<200);
        } while(s.scroll_x || s.scroll_y);
        OK(amdt_viewer_up(v,x,y,&e)); CHECK(!e.action.kind && !amdt_viewer_selection(v));
        OK(amdt_viewer_drag_scroll(v,INT32_MAX,INT32_MAX)); CHECK(!state(v).scroll_y);
        OK(amdt_viewer_down(v,x,y)); OK(amdt_viewer_drag_scroll(v,x,INT32_MAX));
        CHECK(state(v).scroll_y>0);
        amdt_viewer_cancel(v); before=state(v);
        OK(amdt_viewer_drag_scroll(v,INT32_MAX,INT32_MAX));
        CHECK(state(v).scroll_y==before.scroll_y && state(v).scroll_x==before.scroll_x);
        OK(amdt_viewer_up(v,x,y,&e)); CHECK(!e.action.kind);
        OK(amdt_viewer_scroll(v,0,0)); OK(amdt_viewer_down(v,x,y));
        OK(amdt_viewer_drag_scroll(v,x,INT32_MAX));
        CHECK(state(v).scroll_y>0); OK(amdt_viewer_scroll(v,0,0));
        OK(amdt_viewer_drag_scroll(v,x,INT32_MAX)); CHECK(!state(v).scroll_y);
        OK(amdt_viewer_up(v,x,y,&e)); CHECK(!e.action.kind);
        if(mode) {
            hit_point(v,node(d,AMDT_CODE_BLOCK,NULL),&x,&y);
            OK(amdt_viewer_selection_set(v,NULL)); before=state(v);
            OK(amdt_viewer_down(v,x,y)); OK(amdt_viewer_drag_scroll(v,INT32_MAX,INT32_MAX)); s=state(v);
            CHECK(!amdt_viewer_selection(v) && s.scroll_x==before.scroll_x && s.scroll_y==before.scroll_y);
            OK(amdt_viewer_up(v,x,y,&e)); CHECK(!e.action.kind);
        }
        printf("  %s: %u bounded bidirectional ticks, %zu selected bytes at end, no stale action/history push\n",mode?"bidi":"LTR",steps,n);
        amdt_viewer_free(v);
    }
    amdt_free(d);
}
static void unicode_literal_keyboard(void)
{
    amdt_document *d=parse("~~~c\nconst char *s=\"שלום\"; // A\xE2\x80\xAE" "B\n~~~\n");
    amdt_viewer *v=viewer(d,150,60,NULL);
    const amdt_cairo_bidi_page *p=amdt_viewer_bidi_page(v);
    const amdt_bidi_page_box *box=amdt_cairo_bidi_page_box(p,0);
    uint32_t leaf=amdt_get_node(d,box->block)->first_child,off=(uint32_t)strlen("const char *s=\"");
    uint32_t control=off+(uint32_t)strlen("שלום\"; // A"),i;
    amdt_bidi_page_position pos; amdt_caret caret;
    char copy[64]; size_t n;
    OK(amdt_viewer_bidi_caret_set(v,(amdt_caret){leaf,off},AMDT_DISPLAY_AFTER));
    for(i=0;i<4;i++) OK(amdt_viewer_bidi_step(v,-1,1));
    OK(amdt_viewer_copy_selection(v,copy,sizeof(copy),&n)); CHECK(!strcmp(copy,"שלום") && n==8);
    OK(amdt_viewer_bidi_caret_set(v,(amdt_caret){leaf,control},AMDT_DISPLAY_AFTER));
    OK(amdt_viewer_bidi_step(v,1,1));
    OK(amdt_viewer_copy_selection(v,copy,sizeof(copy),&n)); CHECK(n==3 && !memcmp(copy,"\xE2\x80\xAE",3));
    OK(amdt_viewer_resize(v,110,60)); p=amdt_viewer_bidi_page(v);
    OK(amdt_viewer_bidi_caret_get(v,&pos)); OK(amdt_cairo_bidi_page_semantic(p,pos,&caret));
    CHECK(caret.node==leaf && caret.offset==control+3);
    OK(amdt_viewer_copy_selection(v,copy,sizeof(copy),&n)); CHECK(n==3 && !memcmp(copy,"\xE2\x80\xAE",3));
    CHECK(!state(v).can_back);
    puts("  visual keyboard selects Hebrew and one control-label unit, exact logical bytes retained after reflow");
    amdt_viewer_free(v); amdt_free(d);
}
static int box_visible(amdt_viewer *v,uint32_t id)
{
    amdt_bidi_page_caret_rect r[16]; uint32_t n; amdt_viewer_state s=state(v);
    OK(amdt_cairo_bidi_page_target(amdt_viewer_bidi_page(v),id,r,16,&n)); CHECK(n && n<=16);
    return r[0].y>=s.scroll_y && r[n-1].y+r[n-1].height<=s.scroll_y+s.height;
}
static void focus_and_activation(void)
{
    static const char md[]="[one](#end) and [two [שלום] words that wrap](https://x.org) text\n\n"
        "- item [three](#end)\n\n| a | [four](#end) |\n|---|---|\n| [](#end) | [six **bold**](x.md) |\n\n"
        "para\n\npara\n\npara\n\npara\n\n```c\nint x;\n```\n\npara\n\npara\n\n## End\n\n[![alt](p.png)](#one)\n\n```\n```\n";
    amdt_document *d=parse(md),*plain=parse("no target\n");
    amdt_viewer *v=viewer(d,180,90,NULL),*w=viewer(plain,180,90,NULL);
    const amdt_cairo_bidi_page *p=amdt_viewer_bidi_page(v);
    uint32_t order[32],n=0,i,k,count,first; amdt_bidi_page_caret_rect r[16];
    amdt_viewer_event e; amdt_viewer_state s; amdt_cairo_bitmap *plain_view,*focused; size_t stride; int32_t x,y;
    /* the targets that show something, in document order */
    for(i=1;i<amdt_node_count(d);i++) {
        OK(amdt_cairo_bidi_page_target(p,i,r,16,&count)); if(!count) continue;
        order[n++]=i;
        for(k=0;k<count;k++) { /* a box is where the pointer finds the same target */
            amdt_action a=amdt_cairo_bidi_page_action_at(p,180,90,(int32_t)(r[k].x-0)+(int32_t)(r[k].width/2),5,0,r[k].y+r[k].height/2-5);
            CHECK(a.node==i);
        }
    }
    CHECK(n==7); /* one two three four six code image; not the empty link nor the empty code */
    CHECK(!amdt_viewer_bidi_focus(v));
    for(k=0;k<2*n;k++) { OK(amdt_viewer_bidi_focus_step(v,1)); CHECK(amdt_viewer_bidi_focus(v)==order[k%n] && box_visible(v,order[k%n])); }
    for(k=2*n-1;k--;) { OK(amdt_viewer_bidi_focus_step(v,-1)); CHECK(amdt_viewer_bidi_focus(v)==order[k%n] && box_visible(v,order[k%n])); }
    CHECK(!state(v).can_back);
    /* a link inside the document, and back to the exact place with the focus */
    OK(amdt_viewer_bidi_focus_step(v,1)); OK(amdt_viewer_bidi_focus_step(v,1)); CHECK(amdt_viewer_bidi_focus(v)==order[2]);
    s=state(v); OK(amdt_viewer_activate(v,order[2],&e)); CHECK(e.navigation.kind==AMDT_NAV_ANCHOR && state(v).scroll_y>s.scroll_y);
    CHECK(amdt_viewer_bidi_focus(v)==order[2]);
    OK(amdt_viewer_render(v,1,&focused)); amdt_cairo_bitmap_free(focused); /* out of view */
    CHECK(amdt_viewer_back(v) && state(v).scroll_y==s.scroll_y && amdt_viewer_bidi_focus(v)==order[2]);
    /* with the focus out of view the next one is looked for from the view */
    OK(amdt_viewer_scroll(v,0,UINT32_MAX)); OK(amdt_viewer_bidi_focus_step(v,1)); first=amdt_viewer_bidi_focus(v);
    CHECK(first==order[n-1] || first==order[n-2]);
    OK(amdt_viewer_scroll(v,0,0)); OK(amdt_viewer_bidi_focus_step(v,1)); CHECK(amdt_viewer_bidi_focus(v)==order[0]);
    /* it is seen, survives another width, and the pointer takes it away */
    OK(amdt_viewer_resize(v,150,90)); CHECK(amdt_viewer_bidi_focus(v)==order[0]);
    OK(amdt_viewer_render(v,1,&focused)); hit_point(v,order[0],&x,&y); OK(amdt_viewer_down(v,x,y)); amdt_viewer_cancel(v);
    CHECK(!amdt_viewer_bidi_focus(v)); OK(amdt_viewer_hover(v,-1,-1)); /* what the pointer is on is outlined too */
    OK(amdt_viewer_render(v,1,&plain_view));
    { const unsigned char *a=amdt_cairo_bitmap_data(plain_view,&stride),*b=amdt_cairo_bitmap_data(focused,&stride); CHECK(memcmp(a,b,stride*90)); }
    amdt_cairo_bitmap_free(plain_view); amdt_cairo_bitmap_free(focused);
    OK(amdt_viewer_bidi_focus_step(w,1)); CHECK(!amdt_viewer_bidi_focus(w)); OK(amdt_viewer_bidi_focus_step(w,-1)); CHECK(!amdt_viewer_bidi_focus(w));
    CHECK(amdt_viewer_bidi_focus_step(v,0)==AMDT_INVALID_ARGUMENT && amdt_viewer_bidi_focus_step(NULL,1)==AMDT_INVALID_ARGUMENT);
    printf("  %u targets, both ways and around\n",n);
    amdt_viewer_free(v); amdt_viewer_free(w); amdt_free(d); amdt_free(plain);
}
static void extend_other_selections(void)
{
    amdt_document *d=parse("alpha beta gamma\n\nlast\n"); amdt_viewer *v=viewer(d,300,90,NULL);
    const amdt_cairo_bidi_page *p=amdt_viewer_bidi_page(v); const amdt_bidi_page_box *b=amdt_cairo_bidi_page_box(p,0);
    char copy[64]; size_t n; uint32_t x=b->x,y=b->y+5; int found=0;
    for(;x<b->x+b->width && !found;x+=3) {
        OK(amdt_viewer_bidi_select_word(v,(int32_t)x,(int32_t)y));
        if(amdt_viewer_selection(v)) { OK(amdt_viewer_copy_selection(v,copy,sizeof(copy),&n)); found=!strcmp(copy,"beta"); }
    }
    CHECK(found);
    OK(amdt_viewer_bidi_step(v,1,1)); OK(amdt_viewer_bidi_step(v,1,1));
    OK(amdt_viewer_copy_selection(v,copy,sizeof(copy),&n)); CHECK(!strcmp(copy,"beta g"));
    OK(amdt_viewer_bidi_select_all(v)); OK(amdt_viewer_bidi_step(v,-1,1));
    OK(amdt_viewer_copy_selection(v,copy,sizeof(copy),&n)); CHECK(!strcmp(copy,"alpha beta gamma\nlas"));
    amdt_viewer_free(v); amdt_free(d);
}
static amdt_status note_target(const void *page,uint32_t node,amdt_page_rect *r,uint32_t capacity,uint32_t *count)
{ return amdt_cairo_bidi_page_target(page,node,r,capacity,count); }
#include "notes.h"
static void footnotes(void)
{
    static char md[16384]; static const uint32_t widths[]={160,560,900};
    FILE *f=fopen("tests/fixtures/footnotes.md","rb"); size_t n; unsigned i;
    CHECK(f); n=fread(md,1,sizeof(md)-1,f); fclose(f); md[n]=0;
    for(i=0;i<3;i++) {
        amdt_options o; amdt_document *d; amdt_viewer *v;
        amdt_options_init(&o); o.gfm=o.footnotes=1; OK(amdt_parse(md,n,&o,&d));
        OK(amdt_viewer_create_bidi(d,&fonts.fonts,widths[i],300,NULL,&v));
        follow_notes(d,v,amdt_viewer_bidi_page(v),note_target);
        amdt_viewer_free(v); amdt_free(d);
    }
}
int main(int argc,char **argv)
{
    unsigned groups=0; CHECK(argc==3); png_path=argv[2]; OK(host_fonts_load(argv[1],&fonts));
    RUN(gestures_and_actions); RUN(word_selection); RUN(drag_reflow_and_render); RUN(history_and_atomic_resize);
    RUN(visual_keyboard_select_all); RUN(coexistence);
    RUN(vertical_geometry_oracle); RUN(vertical_preferred_x); RUN(drag_scroll_ticks); RUN(unicode_literal_keyboard);
    RUN(focus_and_activation); RUN(extend_other_selections); RUN(footnotes);
    host_fonts_free(&fonts); printf("%u bidi viewer groups passed\n",groups); return 0;
}
