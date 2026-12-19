/* Scrolling, resizing and scaling of the bidi page: see
 * docs/renderer-comparison.md. Not part of any build or test.
 * usage: page_costs FONTS FILE.md      (link like renderer_costs.c) */
#define _POSIX_C_SOURCE 200809L
#include <time.h>
#include "host_fonts.h"
#include "amdt_cairo_bidi_page.h"

static double ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t); return t.tv_sec*1e3+t.tv_nsec/1e6;
}
static int order(const void *a,const void *b)
{
    double x=*(const double *)a,y=*(const double *)b;
    return (x>y)-(x<y);
}
static amdt_document *parse(const unsigned char *text,size_t length)
{
    amdt_options o; amdt_document *d=NULL;
    amdt_options_init(&o); o.gfm=1;
    if(amdt_parse(text,length,&o,&d)!=AMDT_OK) exit(2);
    return d;
}
static void scroll(amdt_document *d,const host_fonts *f,uint32_t step,uint32_t cache)
{
    static double t[3000];
    amdt_bidi_page_options o; amdt_cairo_bidi_page *p=NULL;
    uint32_t y,n=0; double sum=0;
    amdt_bidi_page_options_init(&o); if(cache) o.cache_glyphs=cache;
    if(amdt_cairo_bidi_page_build(d,&f->fonts,620,&o,&p)!=AMDT_OK) exit(3);
    for(y=0;y+480<amdt_cairo_bidi_page_height(p) && n<3000;y+=step) {
        amdt_cairo_bitmap *b=NULL; double start=ms();
        if(amdt_cairo_bidi_page_render(p,620,480,0,y,NULL,NULL,&b)!=AMDT_OK) exit(4);
        t[n]=ms()-start; sum+=t[n++]; amdt_cairo_bitmap_free(b);
    }
    if(n) {
        qsort(t,n,sizeof(*t),order);
        printf("scroll by %4u, cache %5u: mean %.2f ms, p50 %.2f, p99 %.2f, max %.2f; %u views, %u blocks remade\n",
               step,o.cache_glyphs,sum/n,t[n/2],t[n*99/100],t[n-1],n,amdt_cairo_bidi_page_statistics(p).remade);
    }
    amdt_cairo_bidi_page_free(p);
}
static void resize(amdt_document *d,const host_fonts *f)
{
    static const uint32_t widths[]={620,621,640,700,900,620,400,300};
    amdt_cairo_bidi_page *old=NULL; uint32_t i;
    for(i=0;i<sizeof(widths)/sizeof(*widths);i++) {
        amdt_cairo_bidi_page *p=NULL,*fresh=NULL; amdt_bidi_page_options o; double a,b,c;
        amdt_bidi_page_options_init(&o); o.previous=old;
        a=ms(); if(amdt_cairo_bidi_page_build(d,&f->fonts,widths[i],&o,&p)!=AMDT_OK) exit(5);
        b=ms(); if(amdt_cairo_bidi_page_build(d,&f->fonts,widths[i],NULL,&fresh)!=AMDT_OK) exit(5);
        c=ms();
        printf("resize to %3u: %.1f ms with the former page, %.1f ms from nothing; %u of %u blocks kept\n",
               widths[i],b-a,c-b,amdt_cairo_bidi_page_statistics(p).reused,amdt_cairo_bidi_page_statistics(p).scopes);
        amdt_cairo_bidi_page_free(fresh); amdt_cairo_bidi_page_free(old); old=p;
    }
    amdt_cairo_bidi_page_free(old);
}
static void scale(const host_fonts *f)
{
    static const struct { const char *name,*before,*part; } kinds[]={
        {"one paragraph","","A paragraph of plain words that wraps. "},
        {"list items","","- item of a list\n"},
        {"table rows","| x | y | z |\n|---|---|---|\n","| a | b | c |\n"},
        {"code lines","```c\n","int x = 1;\n"}};
    uint32_t k,size;
    for(k=0;k<sizeof(kinds)/sizeof(*kinds);k++) {
        printf("%-13s",kinds[k].name);
        for(size=25000;size<=800000;size*=2) {
            size_t part=strlen(kinds[k].part),at=strlen(kinds[k].before),n=size/part,i;
            unsigned char *s=malloc(at+n*part);
            amdt_document *d; amdt_cairo_bidi_page *p=NULL; amdt_status status; double start;
            if(!s) exit(6);
            memcpy(s,kinds[k].before,at);
            for(i=0;i<n;i++,at+=part) memcpy(s+at,kinds[k].part,part);
            d=parse(s,at); start=ms();
            status=amdt_cairo_bidi_page_build(d,&f->fonts,620,NULL,&p);
            printf("  %uK %.0f ms%s",(unsigned)(at/1000),ms()-start,status==AMDT_OK?"":" FAILED");
            amdt_cairo_bidi_page_free(p); amdt_free(d); free(s);
        }
        putchar('\n');
    }
}
int main(int argc,char **argv)
{
    host_fonts f; unsigned char *text; size_t length; amdt_document *d;
    if(argc!=3) return 2;
    host_fonts_load(argv[1],&f); read_bytes(argv[2],4u<<20,&text,&length);
    d=parse(text,length);
    scroll(d,&f,18,0); scroll(d,&f,18,1); scroll(d,&f,462,0); scroll(d,&f,4801,0);
    resize(d,&f); scale(&f);
    amdt_free(d); free(text); return 0;
}
