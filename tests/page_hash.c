/* One line for each document: what the rich page is and a hash of all its
 * pictures at three widths. Equal lines from two builds, profiles or machines
 * mean equal pictures.  usage: page-hash FONTS FILE... */
#include "amdt_cairo_bidi_page.h"
#include "../tools/host_fonts.h"

enum { VIEW=480 };
int main(int argc,char **argv)
{
    static const uint32_t widths[]={620,333,900};
    host_fonts fonts; int i,bad=0;
    if(argc<3 || host_fonts_load(argv[1],&fonts)!=AMDT_OK) return 2;
    for(i=2;i<argc;i++) {
        unsigned char *text=NULL; size_t n=0; amdt_document *d=NULL; amdt_options o; unsigned k;
        uint32_t hash=2166136261u,lines=0,missing=0; const char *name=strrchr(argv[i],'/');
        amdt_status s=read_bytes(argv[i],8u<<20,&text,&n);
        amdt_options_init(&o); o.gfm=1; o.footnotes=1;
        if(s==AMDT_OK) s=amdt_parse((char *)text,n,&o,&d);
        for(k=0;k<3 && s==AMDT_OK;k++) {
            amdt_cairo_bidi_page *p=NULL; uint32_t y;
            s=amdt_cairo_bidi_page_build(d,&fonts.fonts,widths[k],NULL,&p);
            for(y=0;s==AMDT_OK && y<amdt_cairo_bidi_page_height(p);y+=VIEW) {
                amdt_cairo_bitmap *b=NULL; uint32_t x,r,v;
                s=amdt_cairo_bidi_page_render(p,widths[k],VIEW,0,y,NULL,NULL,&b);
                for(r=0;r<VIEW && s==AMDT_OK;r++) for(x=0;x<widths[k] && s==AMDT_OK;x++) {
                    s=amdt_cairo_bitmap_pixel(b,x,r,&v); hash=(hash^v)*16777619u;
                }
                amdt_cairo_bitmap_free(b);
            }
            if(s==AMDT_OK) { lines+=amdt_cairo_bidi_page_statistics(p).lines; missing+=amdt_cairo_bidi_page_statistics(p).missing; }
            amdt_cairo_bidi_page_free(p);
        }
        printf("%s %s lines=%u missing=%u hash=%08x\n",name?name+1:argv[i],amdt_status_name(s),(unsigned)lines,(unsigned)missing,(unsigned)hash);
        if(s!=AMDT_OK) bad=1;
        amdt_free(d); free(text);
    }
    host_fonts_free(&fonts); return bad;
}
