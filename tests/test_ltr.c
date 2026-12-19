/* The renderer built without the bidirectional algorithm (BIDI=0): text of
 * right-to-left scripts is marked, never shown in the wrong order, and stays
 * whole for copying. */
#include "amdt_viewer_bidi.h"
#include "../tools/host_fonts.h"
#include "amdt_bidi.h"
#define CHECK(x) do { if(!(x)) { fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while(0)
#define OK(x) CHECK((x)==AMDT_OK)
static host_fonts fonts;

static amdt_document *parse(const char *md)
{
    amdt_document *d=NULL; amdt_options o;
    amdt_options_init(&o); o.gfm=1; OK(amdt_parse(md,strlen(md),&o,&d)); return d;
}
static uint32_t missing(const char *md)
{
    amdt_document *d=parse(md); amdt_cairo_bidi_page *p=NULL; amdt_cairo_bitmap *b=NULL; uint32_t n;
    OK(amdt_cairo_bidi_page_build(d,&fonts.fonts,400,NULL,&p));
    OK(amdt_cairo_bidi_page_render(p,400,300,0,0,NULL,NULL,&b)); /* shapes what is shown */
    n=amdt_cairo_bidi_page_statistics(p).missing;
    amdt_cairo_bitmap_free(b); amdt_cairo_bidi_page_free(p); amdt_free(d); return n;
}
static void marks(void)
{
    /* These fonts have both scripts, so a mark is the choice of this build. */
    uint32_t hebrew=missing("ab \xd7\xa9\xd7\x9c\xd7\x95\xd7\x9d cd"),arabic=missing("\xd9\x85\xd8\xb1\xd8\xad\xd8\xa8\xd8\xa7"),latin=missing("Avalia\xc3\xa7\xc3\xa3o, \xd0\xa0\xd1\x83\xd1\x81, \xce\x95\xce\xbb");
    printf("  marks: Hebrew %u, Arabic %u, Latin, Cyrillic and Greek %u\n",(unsigned)hebrew,(unsigned)arabic,(unsigned)latin);
    CHECK(hebrew==4 && arabic==5 && !latin);
}
static void copy(void)
{
    static const char text[]="ab \xd7\xa9\xd7\x9c\xd7\x95\xd7\x9d cd \xd9\x85\xd8\xb1 e";
    amdt_document *d=parse(text); amdt_viewer *v=NULL; amdt_cairo_bitmap *b=NULL; char out[128]; size_t n;
    OK(amdt_viewer_create_bidi(d,&fonts.fonts,300,200,NULL,&v));
    OK(amdt_viewer_bidi_select_all(v)); OK(amdt_viewer_render(v,1,&b));
    OK(amdt_viewer_copy_selection(v,out,sizeof(out),&n));
    CHECK(n==sizeof(text)-1 && !memcmp(out,text,n));
    amdt_cairo_bitmap_free(b); amdt_viewer_free(v); amdt_free(d);
    puts("  the whole text is copied as it was written");
}
static void paragraphs(void)
{
    static const char text[]="a\r\nb\xe2\x80\xa9\xd7\xa9\n\nc\xc2\x85"; /* CRLF, PS, two LF, NEL */
    static const uint32_t length[]={3,4,3,1,3},separator[]={2,3,1,1,2};
    amdt_bidi *a=NULL; uint32_t i,at=0;
    OK(amdt_bidi_build(text,sizeof(text)-1,AMDT_BIDI_AUTO_LTR,&a));
    CHECK(amdt_bidi_paragraph_count(a)==5 && !amdt_bidi_plain(a));
    for(i=0;i<5;i++) {
        const amdt_bidi_paragraph *p=amdt_bidi_get_paragraph(a,i);
        CHECK(p->offset==at && p->length==length[i] && p->separator_bytes==separator[i] && !p->base_level);
        at+=p->length;
    }
    CHECK(at==sizeof(text)-1); amdt_bidi_free(a);
}
static uint32_t encode(uint32_t cp,char *s)
{
    if(cp<0x80) { s[0]=(char)cp; return 1; }
    if(cp<0x800) { s[0]=(char)(0xc0|cp>>6); s[1]=(char)(0x80|(cp&63)); return 2; }
    if(cp<0x10000) { s[0]=(char)(0xe0|cp>>12); s[1]=(char)(0x80|(cp>>6&63)); s[2]=(char)(0x80|(cp&63)); return 3; }
    s[0]=(char)(0xf0|cp>>18); s[1]=(char)(0x80|(cp>>12&63)); s[2]=(char)(0x80|(cp>>6&63)); s[3]=(char)(0x80|(cp&63)); return 4;
}
/* Every character that Unicode gives a right-to-left class gets a mark. */
static void classes(const char *path)
{
    FILE *f=fopen(path,"r"); char line[256]; unsigned n=0;
    CHECK(f);
    while(fgets(line,sizeof(line),f)) {
        unsigned first,last,cp; char kind[8];
        if(line[0]=='#') continue;
        if(sscanf(line,"%x..%x ; %7s",&first,&last,kind)!=3) {
            if(sscanf(line,"%x ; %7s",&first,kind)!=2) continue;
            last=first;
        }
        if(strcmp(kind,"R") && strcmp(kind,"AL")) continue;
        for(cp=first;cp<=last;cp++) {
            char md[16]="x "; uint32_t k;
            if(cp==0x200f) continue; /* RIGHT-TO-LEFT MARK: invisible */
            k=2+encode(cp,md+2); memcpy(md+k," y",3);
            if(missing(md)!=1) { fprintf(stderr,"U+%04X is shown\n",cp); exit(1); }
            n++;
        }
    }
    fclose(f); CHECK(n>1000); printf("  all %u right-to-left characters are marked\n",n);
}
int main(int argc,char **argv)
{
    CHECK(argc==3); OK(host_fonts_load(argv[1],&fonts));
    marks(); copy(); paragraphs(); classes(argv[2]);
    host_fonts_free(&fonts); puts("4 left-to-right profile groups passed"); return 0;
}
