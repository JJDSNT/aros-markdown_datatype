#ifndef AMDT_HOST_SUBSTITUTES_H
#define AMDT_HOST_SUBSTITUTES_H
/* The substitute families the class takes (native/view.c), chosen the same way
 * on the host from a copy of the same font directory, so that pictures can be
 * compared. Files sorted by name; the primary family is the one of the file
 * behind the regular face given. */
#include "amdt_fontinfo.h"
#include "host_fonts.h"
#include <dirent.h>
#include <limits.h>
#include <strings.h>

typedef struct {
    amdt_cairo_font *face[AMDT_CAIRO_FALLBACK_LIMIT][7];
    amdt_cairo_fonts family[AMDT_CAIRO_FALLBACK_LIMIT];
} host_substitutes;

static int host_read_at(void *context,uint32_t offset,void *buffer,uint32_t length)
{
    return !fseek(context,(long)offset,SEEK_SET) && fread(buffer,1,length,context)==length;
}
static int host_by_name(const void *a,const void *b) { return strcmp(a,b); }
static int host_covered(void *context,uint32_t c) { return amdt_cairo_font_has(context,c); }

static void host_substitutes_free(host_substitutes *s)
{
    size_t i,j;
    for(i=0;i<AMDT_CAIRO_FALLBACK_LIMIT;i++) for(j=0;j<7;j++) amdt_cairo_font_free(s->face[i][j]);
    memset(s,0,sizeof(*s));
}

/* Fill fonts->fallback_families for the document from the directory. */
static amdt_status host_substitutes_choose(const char *directory,const char *regular_path,
                                           const char *utf8,size_t length,amdt_cairo_fonts *fonts,
                                           host_substitutes *s)
{
    static const unsigned sizes[]={16,16,16,16,15,28,21};
    char (*file)[256]=NULL,real[PATH_MAX],*base;
    amdt_font_info *info=NULL; amdt_font_family *fam=NULL;
    uint32_t n=0,files=0,count=0,families=0,primary=AMDT_FONT_NONE,chosen[AMDT_CAIRO_FALLBACK_LIMIT],k,i,j,*need=NULL;
    amdt_status status=AMDT_OK;
    struct dirent *e; DIR *d=opendir(directory);
    memset(s,0,sizeof(*s));
    if(!d) return AMDT_INVALID_ARGUMENT;
    while((e=readdir(d))) {
        size_t len=strlen(e->d_name);
        if(len<5 || (strcasecmp(e->d_name+len-4,".ttf") && strcasecmp(e->d_name+len-4,".otf"))) continue;
        file=realloc(file,(n+1)*sizeof(*file)); if(!file) { closedir(d); return AMDT_OUT_OF_MEMORY; }
        snprintf(file[n++],sizeof(*file),"%s",e->d_name);
    }
    closedir(d);
    qsort(file,n,sizeof(*file),host_by_name);
    info=calloc(n?n:1,sizeof(*info));
    for(i=0;info && i<n;i++) {
        char path[4096]; FILE *fp; long size;
        snprintf(path,sizeof(path),"%s/%s",directory,file[i]);
        if(!(fp=fopen(path,"rb"))) continue;
        if(!fseek(fp,0,SEEK_END) && (size=ftell(fp))>0 &&
           amdt_font_info_read(host_read_at,fp,(uint32_t)size,&info[files])==AMDT_OK) memmove(file[files++],file[i],sizeof(*file));
        fclose(fp);
    }
    if(!info || amdt_font_families(info,files,&fam,&families)!=AMDT_OK) { status=AMDT_OUT_OF_MEMORY; goto done; }
    base=realpath(regular_path,real)?strrchr(real,'/')+1:NULL;
    for(i=0;base && i<families && primary==AMDT_FONT_NONE;i++)
        for(j=0;j<AMDT_FONT_FACES;j++) if(fam[i].face[j]!=AMDT_FONT_NONE && !strcasecmp(file[fam[i].face[j]],base)) primary=i;
    status=amdt_font_needed(utf8,length,host_covered,(void *)fonts->regular,&need,&count);
    if(status!=AMDT_OK) goto done;
    k=amdt_font_choose(info,fam,families,primary,need,count,AMDT_CAIRO_FALLBACK_LIMIT,chosen);
    for(i=0;i<k && status==AMDT_OK;i++) {
        amdt_cairo_font **face=s->face[i];
        for(j=0;j<AMDT_FONT_FACES && status==AMDT_OK;j++) if(fam[chosen[i]].face[j]!=AMDT_FONT_NONE) {
            char path[4096]; unsigned char *bytes; size_t len;
            snprintf(path,sizeof(path),"%s/%s",directory,file[fam[chosen[i]].face[j]]);
            status=read_bytes(path,64u<<20,&bytes,&len);
            if(status==AMDT_OK) { status=amdt_cairo_font_create(bytes,len,0,sizes[j],&face[j]); free(bytes); }
        }
        for(j=5;j<7 && status==AMDT_OK;j++) status=amdt_cairo_font_derive(face[1]?face[1]:face[0],sizes[j],&face[j]);
        if(status!=AMDT_OK) break;
        s->family[i].regular=face[0]; s->family[i].bold=face[1]; s->family[i].italic=face[2];
        s->family[i].bold_italic=face[3]; s->family[i].headings[0]=face[5]; s->family[i].headings[1]=face[6];
        fonts->fallback_families[i]=&s->family[i];
    }
done:
    free(need); free(fam);
    for(i=0;i<files;i++) amdt_font_info_clear(&info[i]);
    free(info); free(file);
    if(status!=AMDT_OK) host_substitutes_free(s);
    return status;
}
#endif
