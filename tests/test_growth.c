/* Work must grow with the length of the text, not faster. Counts operations,
 * not time, so the result is the same on every system and under any load:
 * four times the text may take five times the operations at most. The linker
 * puts the counters in front of the functions (--wrap).
 *   usage: test-growth FONTS */
#include "amdt_cairo_bidi_page.h"
#include "amdt_textrows.h"
#include "../tools/host_fonts.h"
#include "long_documents.h"
#include <hb.h>

enum { RUNS,NODES,SHAPES,SHAPED,COUNTERS };
static const char *const names[]={"display runs read","nodes read","calls of hb_shape","characters shaped"};
static unsigned long long count[COUNTERS];
const amdt_display_run *__real_amdt_display_get_run(const amdt_display *,uint32_t);
const amdt_display_run *__wrap_amdt_display_get_run(const amdt_display *d,uint32_t i) { count[RUNS]++; return __real_amdt_display_get_run(d,i); }
const amdt_node *__real_amdt_get_node(const amdt_document *,uint32_t);
const amdt_node *__wrap_amdt_get_node(const amdt_document *d,uint32_t i) { count[NODES]++; return __real_amdt_get_node(d,i); }
void __real_hb_shape(hb_font_t *,hb_buffer_t *,const hb_feature_t *,unsigned);
void __wrap_hb_shape(hb_font_t *f,hb_buffer_t *b,const hb_feature_t *x,unsigned n)
{ count[SHAPES]++; count[SHAPED]+=hb_buffer_get_length(b); __real_hb_shape(f,b,x,n); }

static int work(const kind *k,size_t size,int rich,const host_fonts *f,unsigned long long *out)
{
    static uint16_t advance[256]; size_t n; char *md=kind_text(k,size,&n); amdt_document *d=NULL; amdt_options o; int ok=0,i;
    if(!md) return 0;
    amdt_options_init(&o); o.gfm=1;
    if(amdt_parse(md,n,&o,&d)==AMDT_OK) {
        memset(count,0,sizeof(count));
        if(rich) {
            amdt_cairo_bidi_page *p=NULL; amdt_cairo_bitmap *b=NULL;
            ok=amdt_cairo_bidi_page_build(d,&f->fonts,600,NULL,&p)==AMDT_OK &&
               amdt_cairo_bidi_page_render(p,600,400,0,0,NULL,NULL,&b)==AMDT_OK;
            amdt_cairo_bitmap_free(b); amdt_cairo_bidi_page_free(p);
        } else {
            amdt_textrows r; amdt_textrows_options t={0}; memset(&r,0,sizeof(r));
            for(i=0;i<256;i++) advance[i]=8;
            t.width=600; t.height=16; t.baseline=12; t.advance=advance;
            ok=amdt_textrows_build(d,&t,&r)==AMDT_OK; amdt_textrows_free(&r);
        }
        memcpy(out,count,sizeof(count));
    }
    amdt_free(d); free(md); return ok;
}
int main(int argc,char **argv)
{
    host_fonts f; unsigned i,c,bad=0,checked=0; int rich; double worst=0;
    if(argc!=2 || host_fonts_load(argv[1],&f)!=AMDT_OK) return 2;
    for(i=0;i<sizeof(kinds)/sizeof(kinds[0]);i++) for(rich=0;rich<2;rich++) {
        unsigned long long a[COUNTERS],b[COUNTERS];
        if(!work(&kinds[i],16u*1024u,rich,&f,a) || !work(&kinds[i],64u*1024u,rich,&f,b)) { printf("FAIL %s\n",kinds[i].name); return 3; }
        for(c=0;c<COUNTERS;c++) {
            if(b[c]<1000) continue; /* too few to tell */
            checked++;
            if((double)b[c]/(double)(a[c]+1)>worst) worst=(double)b[c]/(double)(a[c]+1);
            if(b[c]>5*a[c]+1000) { bad++; printf("FAIL %s, %s: %s %llu, then %llu\n",rich?"rich":"text",kinds[i].name,names[c],a[c],b[c]); }
        }
    }
    host_fonts_free(&f);
    if(!bad) printf("%u counters of %u documents grow with the text\n",checked,i);
    return bad!=0;
}
