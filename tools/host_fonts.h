#ifndef AMDT_HOST_FONTS_H
#define AMDT_HOST_FONTS_H
/* Host fixture helper. Explicit files, no system font discovery or fallback. */
#include "amdt_cairo.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    amdt_cairo_font *owned[7];
    amdt_cairo_fonts fonts;
} host_fonts;

static amdt_status read_bytes(const char *path,size_t limit,unsigned char **out,size_t *length)
{
    FILE *fp=fopen(path,"rb");
    long n;
    unsigned char *p;
    *out=NULL; *length=0;
    if (!fp) return AMDT_INVALID_ARGUMENT;
    if (fseek(fp,0,SEEK_END) || (n=ftell(fp))<0 || fseek(fp,0,SEEK_SET)) {
        fclose(fp); return AMDT_INVALID_ARGUMENT;
    }
    if ((unsigned long)n>limit) { fclose(fp); return AMDT_LIMIT; }
    p=malloc(n?(size_t)n:1);
    if (!p) { fclose(fp); return AMDT_OUT_OF_MEMORY; }
    if (fread(p,1,(size_t)n,fp)!=(size_t)n) {
        fclose(fp); free(p); return AMDT_INVALID_ARGUMENT;
    }
    if (fclose(fp)) { free(p); return AMDT_INVALID_ARGUMENT; }
    *out=p; *length=(size_t)n;
    return AMDT_OK;
}

static void host_fonts_free(host_fonts *set)
{
    size_t i;
    for(i=0;i<sizeof(set->owned)/sizeof(set->owned[0]);++i)
        amdt_cairo_font_free(set->owned[i]);
    memset(set,0,sizeof(*set));
}
static amdt_status host_fonts_load(const char *dir,host_fonts *set)
{
    static const char *const names[]={"DejaVuSans.ttf","DejaVuSans-Bold.ttf",
        "DejaVuSans-Oblique.ttf","DejaVuSans-BoldOblique.ttf","DejaVuSansMono.ttf",
        "DejaVuSans-Bold.ttf","DejaVuSans-Bold.ttf"};
    static const unsigned sizes[]={16,16,16,16,15,28,21};
    size_t i;
    memset(set,0,sizeof(*set));
    for(i=0;i<sizeof(names)/sizeof(names[0]);++i) {
        char path[4096];
        unsigned char *bytes=NULL;
        size_t n;
        int written=snprintf(path,sizeof(path),"%s/%s",dir,names[i]);
        amdt_status status;
        if(written<0 || (size_t)written>=sizeof(path)) status=AMDT_LIMIT;
        else {
            status=read_bytes(path,64u*1024u*1024u,&bytes,&n);
            if(status==AMDT_OK) status=amdt_cairo_font_create(bytes,n,0,sizes[i],&set->owned[i]);
        }
        free(bytes);
        if(status!=AMDT_OK) { host_fonts_free(set); return status; }
    }
    set->fonts.regular=set->owned[0]; set->fonts.bold=set->owned[1];
    set->fonts.italic=set->owned[2]; set->fonts.bold_italic=set->owned[3];
    set->fonts.mono=set->owned[4]; set->fonts.headings[0]=set->owned[5];
    set->fonts.headings[1]=set->owned[6];
    return AMDT_OK;
}
#endif
