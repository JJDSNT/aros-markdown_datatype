/* Time, memory and stack of the composition paths under the same conditions:
 * see docs/renderer-comparison.md. Built by build.sh from the sources as they
 * are, and with -DOPTIMIZED from the sources with transferable.patch.
 * usage: costs PATH FONTS FILE.md
 *   PATH  text | original | unindexed | bidi        (text | lazy | bidi when OPTIMIZED)
 * One path and one document per process, so that the peak is its own. */
#define _GNU_SOURCE
#include <time.h>
#include <stdint.h>
#include "host_fonts.h"
#include "amdt_layout.h"
#include "amdt_textrows.h"
#include "amdt_cairo_bidi_page.h"
#ifndef __AROS__
#include <malloc.h>
#include <pthread.h>
#endif

/* The clock of hosted AROS moves in steps of 5 ms. */
#ifdef __AROS__
#define REPEAT 10u
#else
#define REPEAT 1u
#endif
#define VIEW_W 620u
#define VIEW_H 480u
static size_t used,peak,calls;
#ifndef __AROS__ /* linked with --wrap: every allocation of every library */
void *__real_malloc(size_t); void *__real_calloc(size_t,size_t);
void *__real_realloc(void *,size_t); void __real_free(void *);
static void *counted(void *p) { calls++; if(p) { used+=malloc_usable_size(p); if(used>peak) peak=used; } return p; }
void *__wrap_malloc(size_t n) { return counted(__real_malloc(n)); }
void *__wrap_calloc(size_t n,size_t m) { return counted(__real_calloc(n,m)); }
void __wrap_free(void *p) { if(p) used-=malloc_usable_size(p); __real_free(p); }
void *__wrap_realloc(void *p,size_t n)
{
    size_t old=p?malloc_usable_size(p):0;
    void *q=__real_realloc(p,n);
    if(q) { calls++; used+=malloc_usable_size(q); if(used>peak) peak=used; used-=old; }
    return q; /* both blocks can exist while the data moves: the peak has them */
}
#endif
static double ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t); return t.tv_sec*1e3+t.tv_nsec/1e6;
}
enum { TEXT,ORIGINAL,UNINDEXED,LAZY,BIDI };
typedef struct {
    int path;
    amdt_textrows rows;
    amdt_cairo_page *page;
    amdt_cairo_bidi_page *bidi;
} view;
static const amdt_document *doc;
static host_fonts fonts;
static uint16_t advance[256];
static double index_ms,index_sum;
#ifdef OPTIMIZED
static amdt_word_cache *words;
#endif

static void check(amdt_status s,const char *what)
{ if(s!=AMDT_OK) { printf("%s: %s\n",what,amdt_status_name(s)); exit(5); } }
static void lay(view *v,uint32_t width,const view *old)
{
    amdt_status s=AMDT_INVALID_ARGUMENT;
    (void)old;
    if(v->path==TEXT) {
        amdt_textrows_options o={0};
        o.width=width; o.height=16; o.baseline=12; o.advance=advance;
        s=amdt_textrows_build(doc,&o,&v->rows);
    } else if(v->path==BIDI) {
        amdt_bidi_page_options o;
        amdt_bidi_page_options_init(&o); if(old) o.previous=old->bidi;
        s=amdt_cairo_bidi_page_build(doc,&fonts.fonts,width,&o,&v->bidi);
    }
#ifdef OPTIMIZED
    else if(v->path==LAZY)
        s=amdt_cairo_page_build_lazy(doc,&fonts.fonts,width,words,4096,&v->page);
#endif
    else {
        s=amdt_cairo_page_build(doc,&fonts.fonts,width,&v->page);
        if(s==AMDT_OK && v->path==ORIGINAL) {
            double t=ms();
            (void)amdt_cairo_page_prepare_viewport(v->page); index_ms=ms()-t; /* reported apart */
        }
    }
    check(s,"layout");
}
static void drop(view *v)
{
    amdt_textrows_free(&v->rows); amdt_cairo_page_free(v->page); amdt_cairo_bidi_page_free(v->bidi);
    v->page=NULL; v->bidi=NULL;
}
static uint32_t height(const view *v)
{ return v->bidi?amdt_cairo_bidi_page_height(v->bidi):v->page?amdt_cairo_page_height(v->page):v->rows.rows*16u; }
static void draw(const view *v,uint32_t y)
{
    amdt_cairo_bitmap *b=NULL;
    if(v->bidi) check(amdt_cairo_bidi_page_render(v->bidi,VIEW_W,VIEW_H,0,y,NULL,NULL,&b),"view");
    else if(v->page) check(amdt_cairo_render(v->page,VIEW_W,VIEW_H,0,y,&b),"view");
    amdt_cairo_bitmap_free(b);
}
static void scroll(const view *v,const char *name,uint32_t step)
{
    uint32_t y,n=0,limit=v->path==UNINDEXED?100:1500;
    double start=ms(),worst=0;
    if(v->path==TEXT) return; /* the system draws it */
    for(y=step;y+VIEW_H<height(v) && n<limit;y+=step,n++) {
        double t=ms();
        draw(v,y); t=ms()-t; if(t>worst) worst=t;
    }
    if(n) printf(" %s=%.3f %s_max=%.2f",name,(ms()-start)/n,name,worst);
}
#ifdef OPTIMIZED
/* The prototype must draw what the original draws. */
static uint32_t same(void)
{
    amdt_cairo_page *a=NULL,*b=NULL; uint32_t y,bad=0,views=0;
    check(amdt_cairo_page_build(doc,&fonts.fonts,VIEW_W,&a),"reference");
    check(amdt_cairo_page_build_lazy(doc,&fonts.fonts,VIEW_W,words,64,&b),"lazy");
    if(amdt_cairo_page_height(a)!=amdt_cairo_page_height(b) || amdt_cairo_page_width(a)!=amdt_cairo_page_width(b)) bad++;
    for(y=0;y<amdt_cairo_page_height(a);y+=VIEW_H*7u+13u,views++) {
        amdt_cairo_bitmap *p=NULL,*q=NULL; uint32_t i; amdt_cairo_render_stats st;
        check(amdt_cairo_render_profiled(a,VIEW_W,VIEW_H,0,y,NULL,1,&st,&p),"reference");
        check(amdt_cairo_render(b,VIEW_W,VIEW_H,0,y,&q),"lazy");
        {
            size_t m,n; const unsigned char *c=amdt_cairo_bitmap_data(p,&m),*e=amdt_cairo_bitmap_data(q,&n);
            for(i=0;i<VIEW_H;i++) if(memcmp(c+i*m,e+i*n,VIEW_W*4u)) { bad++; break; }
        }
        amdt_cairo_bitmap_free(p); amdt_cairo_bitmap_free(q);
    }
    printf(" compared=%u different=%u",views,bad);
    amdt_cairo_page_free(a); amdt_cairo_page_free(b);
    return bad;
}
#endif
static int run(int argc,char **argv)
{
    static const char *const names[]={"text","original","unindexed","lazy","bidi"};
    static const uint32_t widths[]={621,640,700,900,620,400,300};
    unsigned char *text; size_t length,base=0; double best=1e9,first=1e9,t,total=0;
    view v={0},w={0}; amdt_document *d=NULL; amdt_options o; unsigned i;
    if(argc!=4) return 2;
    for(v.path=0;v.path<5 && strcmp(names[v.path],argv[1]);v.path++) ;
    if(v.path==5) return 2;
#ifndef OPTIMIZED
    if(v.path==LAZY) return 2;
#endif
    for(i=0;i<256;i++) advance[i]=8;
    if(v.path!=TEXT) check(host_fonts_load(argv[2],&fonts),"fonts");
    check(read_bytes(argv[3],8u<<20,&text,&length),"file");
    amdt_options_init(&o); o.gfm=1;
    check(amdt_parse(text,length,&o,&d),"parse"); doc=d; w.path=v.path;
    if(v.path!=TEXT) { /* fill the glyph caches of Cairo and FreeType */
        amdt_cairo_bidi_page *p=NULL; amdt_cairo_bitmap *b=NULL;
        check(amdt_cairo_bidi_page_build(doc,&fonts.fonts,VIEW_W,NULL,&p),"warm");
        check(amdt_cairo_bidi_page_render(p,VIEW_W,VIEW_H,0,0,NULL,NULL,&b),"warm");
        amdt_cairo_bitmap_free(b); amdt_cairo_bidi_page_free(p);
    }
    for(i=0;i<5;i++) {
        unsigned k;
        t=ms();
        for(k=0;k<REPEAT;k++) {
            if(k) drop(&v);
#ifdef OPTIMIZED
            amdt_word_cache_free(words); words=v.path==LAZY?amdt_word_cache_create():NULL;
#endif
            if(i==4) { base=used; peak=used; calls=0; } /* the last one is kept, and gives the memory */
            lay(&v,VIEW_W,NULL); t+=index_ms; index_sum+=index_ms;
        }
        t=(ms()-t)/REPEAT; if(t<best) best=t;
        if(i<4) { double s=ms(); draw(&v,0); s=ms()-s; if(s<first) first=s; drop(&v); }
    }
    printf("%s bytes=%zu layout=%.2f index=%.2f view=%.2f peak_kb=%zu retained_kb=%zu allocations=%zu height=%u",
           argv[1],length,best,index_sum/(5*REPEAT),first,(peak-base)/1024,(used-base)/1024,calls,height(&v));
    scroll(&v,"scroll",18); scroll(&v,"page",462); scroll(&v,"jump",4801);
    printf(" after_kb=%zu",(used-base)/1024);
    for(i=0;i<sizeof(widths)/sizeof(*widths);i++) {
        t=ms(); lay(&w,widths[i],&v); total+=ms()-t; drop(&v); v=w; w.page=NULL; w.bidi=NULL; memset(&w.rows,0,sizeof(w.rows));
    }
    printf(" resize=%.2f",total/i);
    if(v.path==TEXT) { /* the same rows from both builds */
        uint32_t h=2166136261u,k;
        for(k=0;k<v.rows.text_length;k++) h=(h^(unsigned char)v.rows.text[k])*16777619u;
        for(k=0;k<v.rows.run_count;k++) h=(h^v.rows.runs[k].x^v.rows.runs[k].length<<8^v.rows.runs[k].style<<20)*16777619u;
        printf(" rows=%u hash=%08x",v.rows.rows,(unsigned)h);
    }
#ifdef OPTIMIZED
    if(v.path==LAZY) { printf(" words_kb=%zu",amdt_word_cache_bytes(words)/1024); (void)same(); }
#endif
    if(v.path==BIDI) { /* the same pictures from both builds */
        amdt_cairo_bidi_page *p=NULL; uint32_t h=2166136261u,y,i2,x,views=0;
        check(amdt_cairo_bidi_page_build(doc,&fonts.fonts,VIEW_W,NULL,&p),"page");
        for(y=0;y<amdt_cairo_bidi_page_height(p);y+=VIEW_H,views++) {
            amdt_cairo_bitmap *b=NULL; size_t m; const unsigned char *c;
            check(amdt_cairo_bidi_page_render(p,VIEW_W,VIEW_H,0,y,NULL,NULL,&b),"view");
            c=amdt_cairo_bitmap_data(b,&m);
            for(i2=0;i2<VIEW_H;i2++) for(x=0;x<VIEW_W;x++) h=(h^((const uint32_t *)(const void *)(c+i2*m))[x])*16777619u;
            amdt_cairo_bitmap_free(b);
        }
        printf(" views=%u hash=%08x",views,(unsigned)h); amdt_cairo_bidi_page_free(p);
    }
    drop(&v); amdt_free(d); free(text); host_fonts_free(&fonts);
    return 0;
}
#ifdef __AROS__
int main(int argc,char **argv) { int rc=run(argc,argv); putchar('\n'); return rc; }
#else
#define STACK (2u<<20)
static struct { int argc,rc; char **argv; } job;
static void *thread(void *p) { (void)p; job.rc=run(job.argc,job.argv); return NULL; }
int main(int argc,char **argv)
{
    static unsigned char stack[STACK] __attribute__((aligned(4096)));
    pthread_attr_t a; pthread_t t; size_t i;
    job.argc=argc; job.argv=argv; memset(stack,0xa5,STACK);
    pthread_attr_init(&a); pthread_attr_setstack(&a,stack,STACK);
    if(pthread_create(&t,&a,thread,NULL)) return 1;
    pthread_join(t,NULL);
    for(i=0;i<STACK && stack[i]==0xa5;i++) ;
    printf(" stack=%zu\n",(size_t)STACK-i); return job.rc;
}
#endif
