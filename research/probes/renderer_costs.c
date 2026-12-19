/* Time and retained memory of the three composition paths, host only (glibc
 * mallinfo2). Results and method: docs/renderer-comparison.md. Link with the
 * renderer objects of native/ports/tests.sh host, at commit de758cc or earlier
 * for the recorded numbers.
 * usage: renderer_costs FONT_DIR DOCUMENT.md... */
#include "host_fonts.h"
#include "amdt_viewer_bidi.h"
#include "amdt_textrows.h"
#include <malloc.h>
#include <time.h>
static double ms(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec*1e3+t.tv_nsec/1e6;}
static size_t used(void){struct mallinfo2 i=mallinfo2();return i.uordblks+i.hblkhd;}
int main(int c,char**v){host_fonts f;unsigned char*m;size_t n;host_fonts_load(v[1],&f);unsigned short adv[256];for(int i=0;i<256;i++)adv[i]=8;
for(int a=2;a<c;a++){read_bytes(v[a],4<<20,&m,&n);amdt_options o;amdt_document*d;amdt_options_init(&o);o.gfm=1;size_t z=used();amdt_parse(m,n,&o,&d);printf("%s: source %zu KB, model %zu KB\n",strrchr(v[a],'/')+1,n/1024,(used()-z)/1024);
for(int k=0;k<3;k++){double best=1e9,rb=1e9;size_t mem=0;int st=0;for(int r=0;r<7;r++){z=used();double t=ms();
 if(k==0){amdt_textrows_options to={0};amdt_textrows rows;to.width=620;to.advance=(void*)adv;to.height=16;to.baseline=12;st=amdt_textrows_build(d,&to,&rows);t=ms()-t;mem=used()-z;amdt_textrows_free(&rows);rb=0;}
 else{amdt_cairo_page*p=0;amdt_cairo_bidi_page*q=0;amdt_cairo_bitmap*b=0;amdt_bidi_page_options bo;amdt_bidi_page_options_init(&bo);st=k==1?amdt_cairo_page_build(d,&f.fonts,620,&p):amdt_cairo_bidi_page_build(d,&f.fonts,620,&bo,&q);t=ms()-t;mem=used()-z;double s=ms();if(!st)st=k==1?amdt_cairo_render(p,620,480,0,900,&b):amdt_cairo_bidi_page_render(q,620,480,0,900,0,0,&b);s=ms()-s;if(s<rb)rb=s;amdt_cairo_bitmap_free(b);amdt_cairo_page_free(p);amdt_cairo_bidi_page_free(q);}
 if(t<best)best=t;}
 printf("  %-9s %-15s layout %6.1f ms  memory %6zu KB  view %5.1f ms\n",k==0?"text":k==1?"original":"bidi",amdt_status_name(st),best,mem/1024,rb);}
 amdt_free(d);free(m);}
}
