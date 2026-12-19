/* Memory behaviour of the Cairo renderer, the same on the host and on AROS:
 * peak use, nothing left after release, and every single allocation failure
 * ends without a leak, a crash or a lasting error.
 * Known limitation: HarfBuzz does not tell when it has no memory for a font
 * table and goes on with default metrics or without ligatures and kerning,
 * so a few failures give a wrong picture and no error. They are counted: see
 * docs/aros-bugs-and-limitations.md.
 * Link with -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free. */
#include "../tools/host_fonts.h"
#include <cairo.h>

#define CHECK(x) do { if(!(x)) { fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while(0)
#define MAGIC ((size_t)0x414d4454u)
#define HEADER 32 /* keeps 16-byte alignment */

void *__real_malloc(size_t);
void __real_free(void *);
void *__wrap_malloc(size_t);
void *__wrap_calloc(size_t,size_t);
void *__wrap_realloc(void *,size_t);
void __wrap_free(void *);

static size_t live,peak,calls;
static size_t fail_at; /* 1 = the next allocation; 0 = none */
static int failed;

void *__wrap_malloc(size_t n)
{
    size_t *p;
    ++calls;
    if(fail_at && --fail_at==0) { failed=1; return NULL; }
    if(n>(size_t)-1-HEADER || !(p=__real_malloc(n+HEADER))) return NULL;
    p[0]=n; p[1]=MAGIC;
    live+=n; if(live>peak) peak=live;
    return (char *)p+HEADER;
}
void __wrap_free(void *q)
{
    size_t *p;
    if(!q) return;
    p=(size_t *)((char *)q-HEADER);
    CHECK(p[1]==MAGIC); /* every block must come from these functions */
    p[1]=0; live-=p[0]; __real_free(p);
}
void *__wrap_calloc(size_t a,size_t b)
{
    void *p;
    if(b && a>(size_t)-1/b) return NULL;
    p=__wrap_malloc(a*b);
    if(p) memset(p,0,a*b);
    return p;
}
void *__wrap_realloc(void *q,size_t n)
{
    void *p;
    size_t old;
    if(!q) return __wrap_malloc(n);
    old=*(size_t *)((char *)q-HEADER);
    if(!(p=__wrap_malloc(n))) return NULL;
    memcpy(p,q,old<n?old:n); __wrap_free(q);
    return p;
}

static uint32_t picture(const amdt_cairo_bitmap *b)
{
    uint32_t x,y,v,h=2166136261u;
    for(y=0;y<amdt_cairo_bitmap_height(b);++y) for(x=0;x<amdt_cairo_bitmap_width(b);++x) {
        CHECK(amdt_cairo_bitmap_pixel(b,x,y,&v)==AMDT_OK);
        h=(h^v)*16777619u;
    }
    return h;
}

static unsigned char *regular;
static size_t regular_length;

/* Everything from font to picture. */
static amdt_status whole(const char *md,size_t n,uint32_t *hash)
{
    amdt_document *doc=NULL;
    amdt_cairo_font *font=NULL;
    amdt_cairo_fonts fonts;
    amdt_cairo_page *page=NULL;
    amdt_cairo_bitmap *bitmap=NULL;
    amdt_options o;
    amdt_status s;
    memset(&fonts,0,sizeof(fonts)); amdt_options_init(&o); o.gfm=1;
    s=amdt_parse(md,n,&o,&doc);
    if(s==AMDT_OK) s=amdt_cairo_font_create(regular,regular_length,0,16,&font);
    fonts.regular=font;
    if(s==AMDT_OK) s=amdt_cairo_page_build(doc,&fonts,300,&page);
    if(s==AMDT_OK) s=amdt_cairo_render(page,300,120,0,0,&bitmap);
    if(s==AMDT_OK) *hash=picture(bitmap); else CHECK(!bitmap);
    amdt_cairo_bitmap_free(bitmap); amdt_cairo_page_free(page);
    amdt_cairo_font_free(font); amdt_free(doc);
    return s;
}

/* As the class must do it: the fonts are loaded once, the objects come and go. */
static void use(const char *dir,const char *path)
{
    host_fonts fonts,again;
    unsigned char *md;
    size_t n,base,loaded,settled=0,before;
    int round;
    CHECK(read_bytes(path,4u<<20,&md,&n)==AMDT_OK);
    base=live;
    CHECK(host_fonts_load(dir,&fonts)==AMDT_OK); loaded=live;
    for(round=0;round<20;++round) {
        amdt_document *doc;
        amdt_cairo_page *page;
        amdt_cairo_bitmap *bitmap;
        amdt_options o;
        size_t d,p;
        amdt_options_init(&o); o.gfm=1; peak=live; before=live;
        CHECK(amdt_parse(md,n,&o,&doc)==AMDT_OK); d=live-before;
        CHECK(amdt_cairo_page_build(doc,&fonts.fonts,620,&page)==AMDT_OK); p=live-before;
        CHECK(amdt_cairo_render(page,620,480,0,0,&bitmap)==AMDT_OK);
        if(round==1) printf("memory: 7 fonts %lu; one object: document %lu, with page %lu, with 620x480 bitmap %lu, peak %lu\n",
            (unsigned long)(loaded-base),(unsigned long)d,(unsigned long)p,
            (unsigned long)(live-before),(unsigned long)(peak-before));
        amdt_cairo_bitmap_free(bitmap); amdt_cairo_page_free(page); amdt_free(doc);
        if(round==1) settled=live;
        if(round>1) CHECK(live==settled);
    }
    puts("20 objects with the same fonts: no growth");
    /* Cairo keeps the last 256 released scaled fonts, and with each the whole
     * font file: fonts per object would cost this much every time. */
    CHECK(host_fonts_load(dir,&again)==AMDT_OK);
    {
        amdt_document *doc;
        amdt_cairo_page *page;
        amdt_cairo_bitmap *bitmap;
        amdt_options o;
        amdt_options_init(&o); o.gfm=1;
        CHECK(amdt_parse(md,n,&o,&doc)==AMDT_OK);
        CHECK(amdt_cairo_page_build(doc,&again.fonts,620,&page)==AMDT_OK);
        CHECK(amdt_cairo_render(page,620,480,0,0,&bitmap)==AMDT_OK);
        amdt_cairo_bitmap_free(bitmap); amdt_cairo_page_free(page); amdt_free(doc);
    }
    host_fonts_free(&again);
    printf("memory: loading the fonts again and releasing them keeps %lu\n",(unsigned long)(live-settled));
    host_fonts_free(&fonts); free(md);
    cairo_debug_reset_static_data();
}

static void faults(void)
{
    static const char md[]="# T\xc3\xadtulo\n\n**fi** texto ~~riscado~~ [x](#t)\n\n| a | b |\n|---|---|\n| 1 | 2 |\n\n- [x] item\n\n```c\nint x;\n```\n";
    size_t base=live,n,refused=0,survived=0,silent=0;
    uint32_t want,got;
    CHECK(whole(md,sizeof(md)-1,&want)==AMDT_OK);
    cairo_debug_reset_static_data(); CHECK(live==base);
    for(n=1;;++n) {
        amdt_status s;
        failed=0; fail_at=n; got=0;
        s=whole(md,sizeof(md)-1,&got);
        if(!failed) { fail_at=0; CHECK(s==AMDT_OK && got==want); cairo_debug_reset_static_data(); break; }
        if(s==AMDT_OK) { if(got!=want) ++silent; else ++survived; }
        else ++refused;
        /* the next use must work */
        CHECK(whole(md,sizeof(md)-1,&got)==AMDT_OK && got==want);
        cairo_debug_reset_static_data();
        if(live!=base) { fprintf(stderr,"allocation %lu failed: %lu bytes lost\n",(unsigned long)n,(unsigned long)(live-base)); exit(1); }
    }
    printf("memory: %lu allocation failures: %lu refused, %lu without effect, %lu wrong picture without an error\n",
        (unsigned long)(n-1),(unsigned long)refused,(unsigned long)survived,(unsigned long)silent);
    CHECK(refused && silent*10<n);
    puts("allocation failures: no leak, crash or lasting error");
}

int main(int argc,char **argv)
{
    char path[1024];
    CHECK(argc==3);
    CHECK(snprintf(path,sizeof(path),"%s/DejaVuSans.ttf",argv[1])>0);
    CHECK(read_bytes(path,64u<<20,&regular,&regular_length)==AMDT_OK);
    {
        /* HarfBuzz keeps a few tables for the life of the program */
        static const char md[]="# a\n";
        uint32_t h;
        size_t before=live,kept;
        CHECK(whole(md,sizeof(md)-1,&h)==AMDT_OK); cairo_debug_reset_static_data(); kept=live;
        use(argv[1],argv[2]);
        faults();
        CHECK(live==kept); /* nothing more after everything above */
        printf("memory: kept once, for ever %lu\n",(unsigned long)(kept-before));
    }
    free(regular);
    puts("2 renderer memory groups passed");
    return 0;
}
