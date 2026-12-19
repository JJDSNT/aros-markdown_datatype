/* How long a layout goes on after it was asked to stop, for ordinary and for
 * hostile documents. For each one: the whole layout, the longest time between
 * two questions, and a layout stopped just after the question before that
 * longest time, timed until it returns with everything freed.
 *   usage: cancel-latency FONTS KILOBYTES STRIDE LIMIT_MS
 * STRIDE: only every so many questions are looked at, as native/view.c does
 * for the rich view (16); the text rows are asked directly. It fails when a
 * time between questions is over LIMIT_MS, or a layout over ten times that: a
 * time that grows faster than the text gets there. LIMIT_MS 0 only reports. */
#include "amdt_cairo_bidi_page.h"
#include "amdt_textrows.h"
#include "../tools/host_fonts.h"
#include <sys/time.h>

static double now(void) { struct timeval t; gettimeofday(&t,NULL); return (double)t.tv_sec*1e3+(double)t.tv_usec/1e3; }
typedef struct { unsigned stride,calls,asked,stop,worst_at; double last,worst,stopped; } watch;
static int question(void *p)
{
    watch *w=p; double t;
    if(w->calls++%w->stride) return 0;
    t=now(); w->asked++;
    if(w->stop && w->asked>w->stop) return 1; /* requested since the last question */
    if(t-w->last>w->worst) { w->worst=t-w->last; w->worst_at=w->asked-1u; }
    w->last=now(); w->stopped=w->last;
    return 0;
}
typedef struct { const char *name,*head,*part,*tail; } kind;
static const kind kinds[]={
    {"paragraphs","","Plain words of a paragraph, with *style*, `code` and [links](#a) in them, as any text has. And a second sentence to fill it.\n\n",""},
    {"one paragraph","","words of one paragraph without an end, ",""},
    {"accented paragraph","","programa\xc3\xa7\xc3\xa3o r\xc3\xa1pida n\xc3\xa3o \xc3\xa9 \xe2\x80\x9c" "f\xc3\xa1" "cil\xe2\x80\x9d, ",""},
    {"styled paragraph","","a *b* **c** `d` [e](#f) ",""},
    {"one word","","unbreakable",""},
    {"Arabic paragraph","","\xd9\x85\xd8\xb1\xd8\xad\xd8\xa8\xd8\xa7 \xd8\xa8\xd9\x83 ",""},
    {"Cyrillic paragraph","","\xd0\xb1\xd0\xbe\xd0\xbb\xd1\x8c\xd1\x88\xd0\xbe\xd0\xb9 \xd1\x82\xd0\xb5\xd0\xba\xd1\x81\xd1\x82 ",""},
    {"CJK paragraph","","\xe6\xbc\xa2\xe5\xad\x97",""},
    {"combining marks","a","\xcc\x81",""},
    {"code lines","~~~c\n","    if(x) { call(x, \"text\"); } /* comment */\n","~~~\n"},
    {"one code line","~~~\n","int x; ","\n~~~\n"},
    {"table","| a | b | c |\n|---|---|---|\n","| some words | `code` here | 123 |\n",""},
    {"one table cell","| a |\n|---|\n| ","words in a cell ","|\n"},
    {"list","","- an item with some text\n",""},
    {"line breaks","","short\\\n","end"},
};
static amdt_status rich(const amdt_document *d,const host_fonts *f,uint32_t width,watch *w,amdt_cairo_bidi_page **p)
{
    amdt_bidi_page_options o; amdt_bidi_page_options_init(&o); o.cancel=question; o.cancel_context=w;
    return amdt_cairo_bidi_page_build(d,&f->fonts,width,&o,p);
}
static amdt_status text(const amdt_document *d,uint32_t width,watch *w,amdt_textrows *r)
{
    static uint16_t advance[256]; unsigned i; amdt_textrows_options o={0};
    for(i=0;i<256;i++) advance[i]=8;
    o.width=width; o.height=16; o.baseline=12; o.advance=advance; o.cancel=question; o.cancel_context=w;
    return amdt_textrows_build(d,&o,r);
}
int main(int argc,char **argv)
{
    host_fonts fonts; unsigned i,path; size_t size; unsigned stride; double limit,all=0,slowest=0;
    if(argc!=5 || host_fonts_load(argv[1],&fonts)!=AMDT_OK) return 2;
    size=(size_t)atoi(argv[2])*1024u; stride=(unsigned)atoi(argv[3]); limit=atof(argv[4]);
    for(i=0;i<sizeof(kinds)/sizeof(kinds[0]);i++) {
        size_t h=strlen(kinds[i].head),k=strlen(kinds[i].part),t=strlen(kinds[i].tail),n=size/k,j;
        char *md=malloc(h+n*k+t+1); amdt_document *d=NULL; amdt_options o; double parse=now();
        if(!md) return 3;
        memcpy(md,kinds[i].head,h); for(j=0;j<n;j++) memcpy(md+h+j*k,kinds[i].part,k);
        memcpy(md+h+n*k,kinds[i].tail,t+1);
        amdt_options_init(&o); o.gfm=1;
        if(amdt_parse(md,h+n*k+t,&o,&d)!=AMDT_OK) return 4;
        parse=now()-parse;
        for(path=0;path<2;path++) {
            watch w={0},v={0}; amdt_status s; amdt_textrows r; amdt_cairo_bidi_page *p=NULL; double start,total,view=0,late=0;
            memset(&r,0,sizeof(r)); w.stride=v.stride=path?stride:1u;
            start=w.last=now();
            s=path?rich(d,&fonts,600,&w,&p):text(d,600,&w,&r);
            total=now(); if(total-w.last>w.worst) { w.worst=total-w.last; w.worst_at=w.asked; } /* after the last one */
            total-=start;
            if(s==AMDT_OK && p) {
                amdt_cairo_bitmap *b=NULL; double q=now();
                s=amdt_cairo_bidi_page_render(p,600,400,0,amdt_cairo_bidi_page_height(p)/2u,NULL,NULL,&b);
                view=now()-q; amdt_cairo_bitmap_free(b);
            }
            amdt_cairo_bidi_page_free(p); p=NULL; amdt_textrows_free(&r);
            if(s==AMDT_OK && w.worst_at && w.worst_at<w.asked) {
                v.stop=w.worst_at; v.last=now();
                if((path?rich(d,&fonts,600,&v,&p):text(d,600,&v,&r))!=AMDT_CANCELLED || p || r.runs) return 5;
                late=now()-v.stopped;
            }
            printf("%-4s %-18s %s parse=%.1f layout=%.1f questions=%u longest=%.2f stopped=%.2f view=%.1f\n",path?"rich":"text",
                kinds[i].name,amdt_status_name(s),parse,total,w.asked,w.worst,late,view); fflush(stdout);
            if(w.worst>all) all=w.worst;
            if(total>slowest) slowest=total;
            if(s!=AMDT_OK) return 6;
        }
        amdt_free(d); free(md);
    }
    host_fonts_free(&fonts);
    i=limit>0 && (all>limit || slowest>10*limit);
    printf("longest time without a question %.1f ms, longest layout %.1f ms: %s\n",all,slowest,i?"too long":"latency passed");
    return (int)i;
}
