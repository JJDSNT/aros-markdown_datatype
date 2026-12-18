/* Isolated host-only exercise of SheenBidi 3's allocator. Never change
 * the process-global default allocator in the production datatype. */
#include "amdt_bidi.h"
#include <SheenBidi.h>
#include <SBAllocator.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if(!(x)) { fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while(0)
typedef struct { size_t calls,fail_at,live,peak; int injected; } state;

static int fail(state *s)
{
    s->calls++;
    if(s->calls==s->fail_at) { s->injected=1; return 1; }
    return 0;
}
static void *a_malloc(SBUInteger n,void *info)
{
    state *s=info;
    void *p;
    if(fail(s)) return NULL;
    p=malloc(n);
    if(p) { s->live++; if(s->live>s->peak) s->peak=s->live; }
    return p;
}
static void *a_realloc(void *ptr,SBUInteger n,void *info)
{
    state *s=info;
    int is_new=ptr==NULL;
    void *p;
    CHECK(n>0);
    if(fail(s)) return NULL;
    p=realloc(ptr,n);
    if(p && is_new) { s->live++; if(s->live>s->peak) s->peak=s->live; }
    return p;
}
static void a_free(void *ptr,void *info)
{
    state *s=info;
    if(ptr) { CHECK(s->live>0); s->live--; }
    free(ptr);
}
static int exercise(state *s)
{
    static const char text[]="abc (\xd7\x90\xd7\x91 12) \xe2\x81\xa7"
        "\xd8\xa7\xd8\xa8\xe2\x81\xa9\n"
        "\xd7\x90 (xyz) 34 \xd8\xa7\xd8\xa8";
    amdt_bidi *b=NULL;
    amdt_status status=amdt_bidi_build(text,sizeof(text)-1,AMDT_BIDI_AUTO_LTR,&b);
    unsigned i;
    int complete=0;
    if(status==AMDT_OK) {
        CHECK(b && amdt_bidi_paragraph_count(b)==2u);
        for(i=0;i<2u;i++) {
            const amdt_bidi_paragraph *p=amdt_bidi_get_paragraph(b,i);
            amdt_bidi_line *line=NULL;
            CHECK(p);
            status=amdt_bidi_build_line(b,i,p->offset,p->length,&line);
            if(status!=AMDT_OK) { CHECK(status==AMDT_OUT_OF_MEMORY && !line); break; }
            CHECK(line && amdt_bidi_run_count(line)>0);
            amdt_bidi_line_free(line);
        }
        complete=i==2u;
    } else CHECK(status==AMDT_OUT_OF_MEMORY && !b);
    amdt_bidi_free(b);
    CHECK(s->live==0u);
    return complete;
}
int main(void)
{
    state s={0};
    SBAllocatorProtocol protocol={a_malloc,a_realloc,a_free,NULL,NULL,NULL};
    SBAllocatorRef prior=SBAllocatorGetDefault(),a=SBAllocatorCreate(&protocol,&s);
    size_t count,i,oom=0;
    CHECK(a);
    SBAllocatorSetDefault(a);
    CHECK(exercise(&s)); count=s.calls; CHECK(count>0 && count<1000);
    for(i=1;i<=count;i++) {
        memset(&s,0,sizeof(s)); s.fail_at=i;
        if(!exercise(&s)) oom++;
        CHECK(s.injected);
    }
    memset(&s,0,sizeof(s)); CHECK(exercise(&s));
    /* All provider objects destroyed before restoring allocator ownership. */
    SBAllocatorSetDefault(prior); SBAllocatorRelease(a);
    printf("SheenBidi allocator: %zu failure positions, %zu clean OOMs, zero outstanding blocks; retry passed\n",count,oom);
    CHECK(oom==count);
    return 0;
}
