/* Where the bidi compositor spends its layout: own time of each stage, the
 * time of the stages it calls taken out. Host only; built by build.sh.
 * usage: profile FONTS FILE.md */
#define _GNU_SOURCE
#include <time.h>
#include <hb.h>
#include "host_fonts.h"
#include "amdt_cairo_bidi_page.h"
#include "amdt_bidi_wrap.h"
#include "amdt_unicode.h"

enum { REST,DISPLAY,BREAKS,LEVELS,LINE_LEVELS,ITEMIZE,SHAPE,HARFBUZZ,WRAP,STAGES };
static const char *const names[]={"page, caches","display text","graphemes and breaks (libunibreak)",
    "paragraph levels (SheenBidi)","line levels and runs (SheenBidi)","items by script, style and font",
    "our shaping wrapper","hb_shape","fitting lines"};
static double own[STAGES],since; static unsigned calls[STAGES],now; static size_t shaped;
static double ms(void)
{ struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return t.tv_sec*1e3+t.tv_nsec/1e6; }
static unsigned enter(unsigned s) { double t=ms(); unsigned old=now; own[now]+=t-since; since=t; now=s; calls[s]++; return old; }
static void leave(unsigned old) { double t=ms(); own[now]+=t-since; since=t; now=old; }
#define STAGE(type,stage,name,params,args) \
    type __real_##name params; type __wrap_##name params \
    { unsigned old=enter(stage); type result=__real_##name args; leave(old); return result; }
STAGE(amdt_status,DISPLAY,amdt_display_build,(const amdt_document *d,uint32_t b,const amdt_display_options *o,amdt_display **out),(d,b,o,out))
STAGE(amdt_status,DISPLAY,amdt_display_build_group,(const amdt_document *d,uint32_t l,uint32_t f,const amdt_display_options *o,amdt_display **out),(d,l,f,o,out))
STAGE(amdt_status,BREAKS,amdt_display_unicode_build,(const amdt_display *d,amdt_display_unicode **out),(d,out))
STAGE(amdt_status,LEVELS,amdt_bidi_build_display,(const amdt_display *d,amdt_bidi_direction r,amdt_bidi **out),(d,r,out))
STAGE(amdt_status,LINE_LEVELS,amdt_bidi_build_line,(const amdt_bidi *a,uint32_t p,uint32_t o,uint32_t n,amdt_bidi_line **out),(a,p,o,n,out))
STAGE(amdt_status,ITEMIZE,amdt_bidi_shape_line_cached,(const amdt_bidi_shape_analysis *a,uint32_t p,uint32_t o,uint32_t n,const amdt_bidi_shape_fonts *f,unsigned char *c,amdt_bidi_shaped_line **out),(a,p,o,n,f,c,out))
STAGE(amdt_status,WRAP,amdt_bidi_wrap_build,(const amdt_bidi_shape_analysis *a,const amdt_bidi_shape_fonts *f,const amdt_bidi_wrap_options *o,amdt_bidi_wrapped **out),(a,f,o,out))
amdt_status __real_amdt_hb_shape_range(const amdt_hb_font *,const char *,size_t,uint32_t,uint32_t,amdt_hb_direction,uint32_t,amdt_hb_run **);
amdt_status __wrap_amdt_hb_shape_range(const amdt_hb_font *f,const char *c,size_t n,uint32_t o,uint32_t l,amdt_hb_direction d,uint32_t s,amdt_hb_run **out)
{ unsigned old=enter(SHAPE); amdt_status r=__real_amdt_hb_shape_range(f,c,n,o,l,d,s,out); shaped+=l; leave(old); return r; }
void __real_amdt_bidi_free(amdt_bidi *);
void __wrap_amdt_bidi_free(amdt_bidi *a) { unsigned old=enter(LEVELS); __real_amdt_bidi_free(a); leave(old); calls[LEVELS]--; }
void __real_hb_shape(hb_font_t *,hb_buffer_t *,const hb_feature_t *,unsigned);
void __wrap_hb_shape(hb_font_t *f,hb_buffer_t *b,const hb_feature_t *x,unsigned n)
{ unsigned old=enter(HARFBUZZ); __real_hb_shape(f,b,x,n); leave(old); }
int main(int argc,char **argv)
{
    host_fonts f; unsigned char *text; size_t length; amdt_options o; amdt_document *d=NULL;
    unsigned i,k; double total=0; const unsigned rounds=5;
    if(argc!=3 || host_fonts_load(argv[1],&f)!=AMDT_OK || read_bytes(argv[2],8u<<20,&text,&length)!=AMDT_OK) return 2;
    amdt_options_init(&o); o.gfm=1;
    if(amdt_parse(text,length,&o,&d)!=AMDT_OK) return 3;
    for(i=0;i<=rounds;i++) {
        amdt_cairo_bidi_page *p=NULL;
        if(i==1) { memset(own,0,sizeof(own)); memset(calls,0,sizeof(calls)); shaped=0; }
        since=ms(); now=REST;
        if(amdt_cairo_bidi_page_build(d,&f.fonts,620,NULL,&p)!=AMDT_OK) return 4;
        own[now]+=ms()-since; amdt_cairo_bidi_page_free(p);
    }
    for(k=0;k<STAGES;k++) total+=own[k];
    for(k=0;k<STAGES;k++) printf("%-36s %7.1f ms %5.1f%% %8u calls\n",names[k],own[k]/rounds,100*own[k]/total,calls[k]/rounds);
    printf("total %.1f ms; %zu bytes of text shaped for %zu bytes of source\n",total/rounds,shaped/rounds,length);
    amdt_free(d); free(text); host_fonts_free(&f); return 0;
}
