/* What the view of the class must show and copy, from the same renderer on
 * the host. Positions are in pixels of the view, "top" in scroll units.
 *   host_view plan FONTDIR FILE WIDTH HEIGHT          mouse steps and results
 *   host_view tabs FONTDIR FILE WIDTH HEIGHT          how many steps of the focus lead
 *                                                     to the first link that scrolls
 *   host_view missing FONTDIR FILE WIDTH HEIGHT       characters drawn as marks; with
 *                                                     AMDT_FONT_CATALOG, after substitutes
 *   host_view png FONTDIR FILE WIDTH HEIGHT TOP OUT [X1 Y1 X2 Y2]   a picture,
 *                                                     after that selection */
#include "../../tools/host_substitutes.h"
#include "amdt_textrows.h"
#include "amdt_viewer_bidi.h"

#define UNIT 18 /* VIEW_VERT_UNIT in native/view.h */
#define OK(x) do { amdt_status s_=(x); if(s_!=AMDT_OK) { fprintf(stderr,"line %d: %s\n",__LINE__,amdt_status_name(s_)); exit(1); } } while(0)

static amdt_document *doc;
static amdt_viewer *v;

static void at(uint32_t top)
{
    OK(amdt_viewer_selection_set(v,NULL)); OK(amdt_viewer_scroll(v,0,top*UNIT));
}
static uint32_t top_unit(void)
{
    amdt_viewer_state s;
    OK(amdt_viewer_state_get(v,&s));
    if(s.max_y && s.scroll_y==s.max_y) return (s.height+s.max_y+UNIT-1)/UNIT-s.height/UNIT;
    return s.scroll_y/UNIT;
}
static void text(const char *s,size_t n)
{
    char *latin=malloc(2*n+1); size_t i,m=amdt_text_latin1(s,n,latin);
    for(i=0;i<m;i++) if(latin[i]=='\n') fputs("\\n",stdout); else if(latin[i]=='\t') fputs("\\t",stdout); else putchar(latin[i]);
    free(latin);
}
static void result(const char *name,uint32_t top,int x1,int y1,int x2,int y2,int hold,const char *s,size_t n)
{
    printf("%s %u %d %d %d %d %d\t%u\t",name,top,x1,y1,x2,y2,hold,top_unit());
    text(s,n); putchar('\n');
}
static void selected(char *buffer,size_t size,size_t *n)
{
    *n=0;
    if(amdt_viewer_selection(v)) OK(amdt_viewer_copy_selection(v,buffer,size,n));
}
/* The first target of this kind, with the scroll that brings it in view. */
static amdt_viewer_event target(amdt_action_kind kind,uint32_t *top,int *x,int *y,uint32_t width,uint32_t height)
{
    uint32_t t; amdt_viewer_event e;
    for(t=0;;t+=5) {
        at(t);
        for(*y=20;(uint32_t)*y<height-20;*y+=3) for(*x=10;(uint32_t)*x<width;*x+=3) {
            amdt_viewer_state s; amdt_action a;
            OK(amdt_viewer_state_get(v,&s));
            a=amdt_cairo_bidi_page_action_at(amdt_viewer_bidi_page(v),width,height,*x,*y,s.scroll_x,s.scroll_y);
            if(a.kind!=kind) continue;
            if(kind==AMDT_ACTION_LINK) {
                amdt_navigation nav;
                OK(amdt_action_navigation(doc,a,&nav));
                if(nav.kind!=AMDT_NAV_ANCHOR) continue;
            }
            *top=top_unit(); at(*top);
            *x+=2; *y+=2;
            OK(amdt_viewer_down(v,*x,*y)); OK(amdt_viewer_up(v,*x,*y,&e));
            return e;
        }
    }
}
int main(int argc,char **argv)
{
    host_fonts f; unsigned char *bytes; size_t n; uint32_t width,height; static char buffer[65536];
    if(argc<6) return 2;
    OK(host_fonts_load(argv[2],&f)); OK(read_bytes(argv[3],4u<<20,&bytes,&n));
    OK(amdt_text_parse(bytes,n,&doc));
    if(getenv("AMDT_FONT_CATALOG")) { /* the directory the class sees, for its substitutes */
        static host_substitutes subs; char regular[4096];
        snprintf(regular,sizeof(regular),"%s/DejaVuSans.ttf",argv[2]);
        OK(host_substitutes_choose(getenv("AMDT_FONT_CATALOG"),regular,(const char *)bytes,n,&f.fonts,&subs));
    }
    width=(uint32_t)atoi(argv[4]); height=(uint32_t)atoi(argv[5]);
    OK(amdt_viewer_create_bidi(doc,&f.fonts,width,height,NULL,&v));
    if(!strcmp(argv[1],"plan")) {
        amdt_viewer_event e; uint32_t top; int x,y,found=0;
        at(0); OK(amdt_viewer_down(v,60,30)); OK(amdt_viewer_move(v,180,60)); OK(amdt_viewer_up(v,300,90,&e));
        selected(buffer,sizeof(buffer),&n); result("drag",0,60,30,300,90,0,buffer,n);
        at(3); OK(amdt_viewer_down(v,200,150)); OK(amdt_viewer_up(v,40,20,&e));
        selected(buffer,sizeof(buffer),&n); result("back",3,200,150,40,20,0,buffer,n);
        at(0);
        for(y=50;y<90 && !found;y+=4) for(x=20;x<400 && !found;x+=4) {
            OK(amdt_viewer_bidi_select_word(v,x,y)); selected(buffer,sizeof(buffer),&n);
            if(n==6 && !memcmp(buffer,"nativo",6)) { found=1; result("word",0,x+3,y,x+3,y,0,buffer,n); }
        }
        if(!found) return 1;
        e=target(AMDT_ACTION_LINK,&top,&x,&y,width,height); result("link",top,x,y,x,y,0,"none",4);
        e=target(AMDT_ACTION_COPY_CODE,&top,&x,&y,width,height);
        OK(amdt_action_copy_code(doc,e.action,buffer,sizeof(buffer),&n)); result("code",top,x,y,x,y,0,buffer,n);
        /* held below the view: it scrolls for as long as the host holds */
        at(0); printf("hold 0 100 200 100 %u 1\t+\t*\n",height+30);
    } else if(!strcmp(argv[1],"missing")) {
        printf("%u\n",amdt_cairo_bidi_page_statistics(amdt_viewer_bidi_page(v)).missing);
    } else if(!strcmp(argv[1],"tabs")) {
        unsigned steps=0; amdt_viewer_event e; amdt_viewer_state before,after;
        do {
            if(++steps>200) return 1;
            OK(amdt_viewer_bidi_focus_step(v,1)); OK(amdt_viewer_state_get(v,&before));
            OK(amdt_viewer_activate(v,amdt_viewer_bidi_focus(v),&e)); OK(amdt_viewer_state_get(v,&after));
            if(after.can_back) (void)amdt_viewer_back(v);
        } while(e.navigation.kind!=AMDT_NAV_ANCHOR || after.scroll_y<before.scroll_y+height/2);
        printf("%u\n",steps);
    } else {
        amdt_cairo_bitmap *b; amdt_viewer_event e;
        if(argc<8) return 2;
        at((uint32_t)atoi(argv[6]));
        if(argc==12) { OK(amdt_viewer_down(v,atoi(argv[8]),atoi(argv[9]))); OK(amdt_viewer_up(v,atoi(argv[10]),atoi(argv[11]),&e)); }
        OK(amdt_viewer_render(v,1,&b)); OK(amdt_cairo_bitmap_png(b,argv[7])); amdt_cairo_bitmap_free(b);
    }
    amdt_viewer_free(v); amdt_free(doc); free(bytes); host_fonts_free(&f);
    return 0;
}
