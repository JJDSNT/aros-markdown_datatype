#include "amdt_display.h"
#include <stdlib.h>
#include <string.h>

#define DEPTH_LIMIT 128u

struct amdt_display {
    const amdt_document *doc;
    amdt_allocator alloc;
    uint32_t block,group,stop,count,length;
    char *text;
    amdt_display_run *runs;
};
typedef struct { amdt_style style; uint32_t link,image; } attributes;
typedef struct {
    amdt_display *display;
    amdt_display_options opt;
    size_t text_cap,run_cap;
    uint32_t input,nodes;
    amdt_status error;
    uint32_t steps; /* see poll */
    amdt_display_run gap;
    int has_gap,line_has_text;
} builder;

static void *a_alloc(void *ctx,size_t n) { (void)ctx; return malloc(n); }
static void *a_resize(void *ctx,void *p,size_t n) { (void)ctx; return realloc(p,n); }
static void a_release(void *ctx,void *p) { (void)ctx; free(p); }

void amdt_display_options_init(amdt_display_options *o)
{
    if(!o) return;
    memset(o,0,sizeof(*o));
    o->max_bytes=AMDT_SPAN_LIMIT; o->max_runs=AMDT_UNLIMITED;
    o->max_input_bytes=AMDT_UNLIMITED; o->max_nodes=AMDT_UNLIMITED;
}

void amdt_display_free(amdt_display *d)
{
    amdt_allocator a;
    if(!d) return;
    a=d->alloc;
    if(d->runs) a.release(a.context,d->runs);
    if(d->text) a.release(a.context,d->text);
    a.release(a.context,d);
}

static int fail(builder *b,amdt_status error)
{ if(b->error==AMDT_OK) b->error=error; return 0; }
/* Called for every character: ask at the first one and then now and then. */
static int poll(builder *b)
{ return (b->steps++&255u) || !(b->opt.cancel && b->opt.cancel(b->opt.cancel_context)) || fail(b,AMDT_CANCELLED); }
static int reserve(builder *b,void **ptr,size_t *cap,size_t need,size_t limit,size_t elem)
{
    size_t n;
    void *p;
    amdt_allocator a=b->display->alloc;
    if(need>limit || need>SIZE_MAX/elem) return fail(b,AMDT_LIMIT);
    if(need<=*cap) return 1;
    n=*cap?*cap:(limit<16?limit:16);
    while(n<need) {
        if(n>limit/2) { n=limit; break; }
        n*=2;
    }
    if(n>SIZE_MAX/elem) n=need;
    p=*ptr?a.resize(a.context,*ptr,n*elem):a.allocate(a.context,n*elem);
    if(!p) return fail(b,AMDT_OUT_OF_MEMORY);
    *ptr=p; *cap=n; return 1;
}
static amdt_display_run run(attributes a,amdt_caret start,amdt_caret end,uint32_t flags)
{
    amdt_display_run r={0};
    r.start=start; r.end=end; r.style=a.style; r.link=a.link; r.image=a.image; r.flags=flags;
    return r;
}
static int append(builder *b,const char *s,size_t n,amdt_display_run r)
{
    amdt_display *d=b->display;
    void *p=d->text;
    if(!n || n>b->opt.max_bytes-d->length || d->count>=b->opt.max_runs)
        return fail(b,AMDT_LIMIT);
    if(!reserve(b,&p,&b->text_cap,(size_t)d->length+n+1,(size_t)b->opt.max_bytes+1,1))
        return 0;
    d->text=p; p=d->runs;
    if(!reserve(b,&p,&b->run_cap,(size_t)d->count+1,b->opt.max_runs,sizeof(r))) return 0;
    d->runs=p;
    r.offset=d->length; r.length=(uint32_t)n;
    memcpy(d->text+d->length,s,n); d->length+=(uint32_t)n; d->text[d->length]=0;
    d->runs[d->count++]=r;
    return 1;
}
static int flush_gap(builder *b)
{
    if(!b->has_gap) return 1;
    b->has_gap=0;
    return append(b," ",1,b->gap);
}
static void gap(builder *b,attributes a,amdt_caret start,amdt_caret end)
{
    if(!b->line_has_text) return;
    if(b->has_gap) b->gap.end=end;
    else { b->gap=run(a,start,end,AMDT_DISPLAY_SPACE); b->has_gap=1; }
}
static int ascii_space(unsigned char c)
{ return c==' ' || c=='\t' || c=='\r' || c=='\n' || c=='\f' || c=='\v'; }
static int charge_input(builder *b,size_t n)
{
    if(n>b->opt.max_input_bytes-b->input) return fail(b,AMDT_LIMIT);
    b->input+=(uint32_t)n; return 1;
}
static int leaf(builder *b,uint32_t id,const amdt_node *node,attributes a)
{
    amdt_view v=amdt_string(b->display->doc,node->text);
    size_t pos=0,end;
    int literal=(a.style.flags&AMDT_STYLE_CODE)!=0;
    if(!charge_input(b,v.length)) return 0;
    if(literal) {
        if(!v.length) return 1;
        if(!flush_gap(b) || !append(b,v.data,v.length,
            run(a,(amdt_caret){id,0},(amdt_caret){id,(uint32_t)v.length},AMDT_DISPLAY_LITERAL))) return 0;
        b->line_has_text=1; return 1;
    }
    while(pos<v.length) {
        int space=ascii_space((unsigned char)v.data[pos]);
        if(!poll(b)) return 0;
        for(end=pos+1;end<v.length && ascii_space((unsigned char)v.data[end])==space;++end)
            if(!(end&4095u) && !poll(b)) return 0;
        if(space) gap(b,a,(amdt_caret){id,(uint32_t)pos},(amdt_caret){id,(uint32_t)end});
        else {
            if(!flush_gap(b) || !append(b,v.data+pos,end-pos,
                run(a,(amdt_caret){id,(uint32_t)pos},(amdt_caret){id,(uint32_t)end},0))) return 0;
            b->line_has_text=1;
        }
        pos=end;
    }
    return 1;
}

static int walk(builder *b,uint32_t id,attributes a,unsigned depth)
{
    const amdt_node *n=amdt_get_node(b->display->doc,id);
    uint32_t i;
    if(!poll(b)) return 0;
    if(!n) return fail(b,AMDT_INVALID_ARGUMENT);
    if(depth>DEPTH_LIMIT || b->nodes>=b->opt.max_nodes) return fail(b,AMDT_LIMIT);
    ++b->nodes;
    switch(n->kind) {
    case AMDT_EMPHASIS: a.style.flags|=AMDT_STYLE_EMPHASIS; break;
    case AMDT_STRONG: a.style.flags|=AMDT_STYLE_STRONG; break;
    case AMDT_STRIKE: a.style.flags|=AMDT_STYLE_STRIKE; break;
    case AMDT_LINK: a.style.flags|=AMDT_STYLE_LINK; a.link=id; break;
    case AMDT_IMAGE: {
        uint32_t width,height;
        a.style.flags|=AMDT_STYLE_IMAGE_ALT; a.image=id;
        if(amdt_picture_fit(b->opt.pictures,id,AMDT_PICTURE_SIDE,&width,&height)) {
            amdt_caret start,end;
            amdt_picture_range(b->display->doc,id,&start,&end);
            if(!flush_gap(b) || !append(b,"\xef\xbf\xbc",3,run(a,start,end,AMDT_DISPLAY_PICTURE))) return 0;
            b->line_has_text=1; return 1;
        }
        break;
    }
    case AMDT_INLINE_CODE: a.style.flags|=AMDT_STYLE_CODE; break;
    case AMDT_HTML_TEXT:
        a.style.flags|=AMDT_STYLE_LITERAL_HTML;
        return leaf(b,id,n,a);
    case AMDT_CODE_TEXT:
        a.style.flags|=AMDT_STYLE_CODE;
        return leaf(b,id,n,a);
    case AMDT_TEXT: return leaf(b,id,n,a);
    case AMDT_SOFT_BREAK:
        if(!charge_input(b,1)) return 0;
        gap(b,a,(amdt_caret){id,0},(amdt_caret){id,1}); return 1;
    case AMDT_HARD_BREAK:
        if(!charge_input(b,1)) return 0;
        b->has_gap=0; b->line_has_text=0;
        return append(b,"\n",1,run(a,(amdt_caret){id,0},(amdt_caret){id,1},AMDT_DISPLAY_HARD));
    default: return fail(b,AMDT_INVALID_ARGUMENT);
    }
    for(i=n->first_child;i!=AMDT_NONE;i=amdt_get_node(b->display->doc,i)->next_sibling)
        if(!walk(b,i,a,depth+1)) return 0;
    return 1;
}

static int scope(amdt_kind kind)
{
    return kind==AMDT_PARAGRAPH || kind==AMDT_HEADING ||
           kind==AMDT_TABLE_HEADER || kind==AMDT_TABLE_CELL;
}

static int inline_kind(amdt_kind k)
{
    switch(k) {
    case AMDT_EMPHASIS: case AMDT_STRONG: case AMDT_STRIKE: case AMDT_LINK:
    case AMDT_IMAGE: case AMDT_INLINE_CODE: case AMDT_TEXT: case AMDT_CODE_TEXT:
    case AMDT_HTML_TEXT: case AMDT_SOFT_BREAK: case AMDT_HARD_BREAK: return 1;
    default: return 0;
    }
}

/* Model IDs are preorder (also used by logical selection). If first is
 * not the first direct child, the immediately preceding node is the last
 * descendant of its previous sibling. Walk up to that sibling, rather
 * than rescan the complete list item for every group. */
static int group_start(const amdt_document *doc,uint32_t item,uint32_t first)
{
    const amdt_node *root=amdt_get_node(doc,item),*n=amdt_get_node(doc,first);
    uint32_t id;
    if(!root || root->kind!=AMDT_LIST_ITEM || !n || n->parent!=item || !inline_kind(n->kind)) return 0;
    if(first==root->first_child) return 1;
    for(id=first-1;(n=amdt_get_node(doc,id))!=NULL;id=n->parent) {
        if(n->parent==item) return !inline_kind(n->kind);
        if(n->parent==AMDT_NONE) break;
    }
    return 0;
}

uint32_t amdt_display_next_group(const amdt_document *doc,uint32_t list_item,uint32_t previous)
{
    const amdt_node *n=amdt_get_node(doc,list_item);
    uint32_t i;
    if(!n || n->kind!=AMDT_LIST_ITEM) return AMDT_NONE;
    i=n->first_child;
    if(previous!=AMDT_NONE) {
        if(!group_start(doc,list_item,previous)) return AMDT_NONE;
        i=previous;
        while(i!=AMDT_NONE && inline_kind(amdt_get_node(doc,i)->kind))
            i=amdt_get_node(doc,i)->next_sibling;
    }
    while(i!=AMDT_NONE && !inline_kind(amdt_get_node(doc,i)->kind))
        i=amdt_get_node(doc,i)->next_sibling;
    return i;
}

static amdt_status build_scope(const amdt_document *doc,uint32_t block,uint32_t group,
                              const amdt_display_options *options,amdt_display **out)
{
    builder b;
    amdt_allocator a;
    attributes attr={{0,0},AMDT_NONE,AMDT_NONE};
    const amdt_node *n=amdt_get_node(doc,block);
    uint32_t i;
    memset(&b,0,sizeof(b));
    if(options) b.opt=*options; else amdt_display_options_init(&b.opt);
    if(!b.opt.max_bytes || b.opt.max_bytes>AMDT_SPAN_LIMIT ||
       !b.opt.max_runs || !b.opt.max_input_bytes || !b.opt.max_nodes)
        return AMDT_INVALID_ARGUMENT;
    a=b.opt.allocator;
    if(!a.allocate && !a.resize && !a.release) {
        a.allocate=a_alloc; a.resize=a_resize; a.release=a_release;
    } else if(!a.allocate || !a.resize || !a.release) return AMDT_INVALID_ARGUMENT;
    if(!poll(&b)) return b.error;
    b.display=a.allocate(a.context,sizeof(*b.display));
    if(!b.display) return AMDT_OUT_OF_MEMORY;
    memset(b.display,0,sizeof(*b.display));
    b.display->doc=doc; b.display->block=block; b.display->group=group;
    b.display->stop=AMDT_NONE; b.display->alloc=a;
    if(n->kind==AMDT_HEADING) attr.style.heading_level=n->heading_level;
    if(n->kind==AMDT_TABLE_HEADER) attr.style.flags|=AMDT_STYLE_STRONG;
    for(i=group==AMDT_NONE?n->first_child:group;i!=AMDT_NONE;i=amdt_get_node(doc,i)->next_sibling) {
        if(group!=AMDT_NONE && !inline_kind(amdt_get_node(doc,i)->kind)) break;
        if(!walk(&b,i,attr,1)) { amdt_display_free(b.display); return b.error; }
    }
    b.display->stop=i;
    *out=b.display; return AMDT_OK;
}

amdt_status amdt_display_build(const amdt_document *doc,uint32_t block,
                              const amdt_display_options *options,amdt_display **out)
{
    const amdt_node *n=amdt_get_node(doc,block);
    if(!out) return AMDT_INVALID_ARGUMENT;
    *out=NULL;
    if(!n || !scope(n->kind)) return AMDT_INVALID_ARGUMENT;
    return build_scope(doc,block,AMDT_NONE,options,out);
}

amdt_status amdt_display_build_group(const amdt_document *doc,uint32_t block,uint32_t first,
                                    const amdt_display_options *options,amdt_display **out)
{
    if(!out) return AMDT_INVALID_ARGUMENT;
    *out=NULL;
    if(!group_start(doc,block,first)) return AMDT_INVALID_ARGUMENT;
    return build_scope(doc,block,first,options,out);
}

const amdt_document *amdt_display_document(const amdt_display *d) { return d?d->doc:NULL; }
uint32_t amdt_display_block(const amdt_display *d) { return d?d->block:AMDT_NONE; }
uint32_t amdt_display_group(const amdt_display *d) { return d?d->group:AMDT_NONE; }
amdt_view amdt_display_text(const amdt_display *d)
{ return d?(amdt_view){d->text?d->text:"",d->length}:(amdt_view){NULL,0}; }
uint32_t amdt_display_run_count(const amdt_display *d) { return d?d->count:0; }
const amdt_display_run *amdt_display_get_run(const amdt_display *d,uint32_t index)
{ return d && index<d->count?&d->runs[index]:NULL; }
static int affinity_valid(amdt_display_affinity a)
{ return a==AMDT_DISPLAY_BEFORE || a==AMDT_DISPLAY_AFTER; }
static int before(amdt_caret a,amdt_caret b)
{ return a.node<b.node || (a.node==b.node && a.offset<b.offset); }
static int equal(amdt_caret a,amdt_caret b)
{ return a.node==b.node && a.offset==b.offset; }
static int boundary(const amdt_display *d,uint32_t at)
{
    return d && at<=d->length && (at==d->length || ((unsigned char)d->text[at]&0xc0u)!=0x80u);
}

amdt_status amdt_display_to_semantic(const amdt_display *d,uint32_t offset,
                                    amdt_display_affinity affinity,amdt_caret *out)
{
    uint32_t lo=0,hi;
    const amdt_display_run *r;
    if(!out || !boundary(d,offset) || !d->count || !affinity_valid(affinity))
        return AMDT_INVALID_ARGUMENT;
    hi=d->count;
    while(lo<hi) {
        uint32_t m=lo+(hi-lo)/2;
        if(d->runs[m].offset+d->runs[m].length<offset) lo=m+1; else hi=m;
    }
    r=&d->runs[lo];
    if(offset==r->offset+r->length) {
        *out=affinity==AMDT_DISPLAY_AFTER && lo+1<d->count?d->runs[lo+1].start:r->end;
    } else if(offset==r->offset) *out=r->start;
    else *out=(amdt_caret){r->start.node,r->start.offset+offset-r->offset};
    return AMDT_OK;
}

amdt_status amdt_display_from_semantic(const amdt_display *d,amdt_caret caret,
                                      amdt_display_affinity affinity,uint32_t *out)
{
    amdt_selection valid;
    const amdt_node *n;
    const amdt_display_run *r;
    uint32_t lo=0,hi,id;
    if(!d || !out || !affinity_valid(affinity) ||
       amdt_selection_init(d->doc,caret,caret,&valid)!=AMDT_OK) return AMDT_INVALID_ARGUMENT;
    for(id=caret.node;id!=d->block;) {
        n=amdt_get_node(d->doc,id);
        if(!n || n->parent==AMDT_NONE) return AMDT_INVALID_ARGUMENT;
        if(n->parent==d->block && d->group!=AMDT_NONE &&
           (id<d->group || (d->stop!=AMDT_NONE && id>=d->stop))) return AMDT_INVALID_ARGUMENT;
        id=n->parent;
    }
    hi=d->count;
    while(lo<hi) {
        uint32_t m=lo+(hi-lo)/2;
        if(before(d->runs[m].end,caret)) lo=m+1; else hi=m;
    }
    if(lo==d->count) { *out=d->length; return AMDT_OK; }
    r=&d->runs[lo];
    if(!before(r->start,caret)) *out=r->offset;
    else if(equal(r->end,caret)) *out=r->offset+r->length;
    else if(r->flags&(AMDT_DISPLAY_SPACE|AMDT_DISPLAY_PICTURE))
        *out=r->offset+(affinity==AMDT_DISPLAY_AFTER?r->length:0u);
    else *out=r->offset+caret.offset-r->start.offset;
    return AMDT_OK;
}

amdt_status amdt_display_selection(const amdt_display *d,uint32_t start,uint32_t end,
                                   amdt_selection *out)
{
    amdt_caret a,b;
    amdt_selection result;
    amdt_status status;
    if(!out || start>end) return AMDT_INVALID_ARGUMENT;
    status=amdt_display_to_semantic(d,start,AMDT_DISPLAY_AFTER,&a);
    if(status!=AMDT_OK) return status;
    if(start==end) b=a;
    else {
        status=amdt_display_to_semantic(d,end,AMDT_DISPLAY_BEFORE,&b);
        if(status!=AMDT_OK) return status;
    }
    status=amdt_selection_init(d->doc,a,b,&result);
    if(status==AMDT_OK) *out=result;
    return status;
}
