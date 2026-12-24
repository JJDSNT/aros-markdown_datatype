#include "amdt_display_unicode.h"
#include <stdlib.h>

struct amdt_display_unicode {
    const amdt_display *display;
    unsigned char *flags;
    uint32_t length;
};
void amdt_display_unicode_free(amdt_display_unicode *a)
{
    if(!a) return;
    free(a->flags); free(a);
}
amdt_status amdt_display_unicode_build(const amdt_display *d,amdt_display_unicode **out)
{
    amdt_display_unicode *a;
    amdt_view v=amdt_display_text(d);
    amdt_status status;
    uint32_t i;
    if(!out) return AMDT_INVALID_ARGUMENT;
    *out=NULL;
    if(!d) return AMDT_INVALID_ARGUMENT;
    a=calloc(1,sizeof(*a));
    if(!a) return AMDT_OUT_OF_MEMORY;
    a->display=d; a->length=(uint32_t)v.length;
    if(v.length) {
        a->flags=malloc(v.length);
        if(!a->flags) { amdt_display_unicode_free(a); return AMDT_OUT_OF_MEMORY; }
        status=amdt_unicode_boundaries(v.data,v.length,a->flags,v.length);
        if(status!=AMDT_OK) { amdt_display_unicode_free(a); return status; }
        /* A mark behind a picture has nothing to combine with. */
        for(i=0;i<amdt_display_run_count(d);i++) {
            const amdt_display_run *r=amdt_display_get_run(d,i);
            if(!(r->flags&AMDT_DISPLAY_PICTURE)) continue;
            a->flags[r->offset+r->length-1]|=AMDT_U_GRAPHEME;
            if(r->offset) a->flags[r->offset-1]|=AMDT_U_GRAPHEME;
        }
    }
    *out=a; return AMDT_OK;
}
const unsigned char *amdt_display_unicode_flags(const amdt_display_unicode *a,size_t *length)
{
    if(length) *length=a?a->length:0;
    return a?a->flags:NULL;
}
static int boundary(const amdt_display_unicode *a,uint32_t pos)
{ return !pos || pos==a->length || (a->flags[pos-1]&AMDT_U_GRAPHEME)!=0; }
amdt_status amdt_display_unicode_snap(const amdt_display_unicode *a,uint32_t offset,
                                     amdt_display_affinity affinity,uint32_t *snapped,amdt_caret *caret)
{
    amdt_status status;
    amdt_caret result;
    if(!a || !snapped || !caret) return AMDT_INVALID_ARGUMENT;
    status=amdt_display_to_semantic(a->display,offset,affinity,&result);
    if(status!=AMDT_OK) return status;
    if(affinity==AMDT_DISPLAY_BEFORE) {
        while(!boundary(a,offset)) --offset;
    } else {
        while(!boundary(a,offset)) ++offset;
    }
    status=amdt_display_to_semantic(a->display,offset,affinity,&result);
    if(status==AMDT_OK) { *snapped=offset; *caret=result; }
    return status;
}
amdt_status amdt_display_unicode_selection(const amdt_display_unicode *a,uint32_t start,
                                         uint32_t end,amdt_selection *out)
{
    uint32_t lo,hi;
    amdt_caret caret;
    amdt_status status;
    if(!a || !out || start>end) return AMDT_INVALID_ARGUMENT;
    status=amdt_display_unicode_snap(a,start,start==end?AMDT_DISPLAY_AFTER:AMDT_DISPLAY_BEFORE,&lo,&caret);
    if(status!=AMDT_OK) return status;
    if(start==end) hi=lo;
    else {
        status=amdt_display_unicode_snap(a,end,AMDT_DISPLAY_AFTER,&hi,&caret);
        if(status!=AMDT_OK) return status;
    }
    return amdt_display_selection(a->display,lo,hi,out);
}
