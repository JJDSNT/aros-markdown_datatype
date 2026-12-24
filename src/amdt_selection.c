#include "amdt_selection.h"
#include <string.h>

static int before(amdt_caret a, amdt_caret b)
{ return a.node<b.node || (a.node==b.node && a.offset<b.offset); }

static uint32_t leaf_length(const amdt_node *n)
{
    if (!n) return 0;
    switch (n->kind) {
    case AMDT_TEXT: case AMDT_CODE_TEXT: case AMDT_HTML_TEXT: return n->text.length;
    case AMDT_SOFT_BREAK: case AMDT_HARD_BREAK: return 1;
    /* Without alternative text the picture itself is all there is to select. */
    case AMDT_IMAGE: return n->first_child==AMDT_NONE;
    default: return 0;
    }
}
uint32_t amdt_selection_length(const amdt_document *d, uint32_t node)
{ return leaf_length(amdt_get_node(d,node)); }
static int valid_caret(const amdt_document *d, amdt_caret p)
{
    const amdt_node *n=amdt_get_node(d,p.node);
    uint32_t len=leaf_length(n);
    amdt_view v;
    if (!len || p.offset>len) return 0;
    if (n->kind==AMDT_SOFT_BREAK || n->kind==AMDT_HARD_BREAK || n->kind==AMDT_IMAGE || p.offset==len) return 1;
    v=amdt_string(d,n->text);
    return v.data && ((unsigned char)v.data[p.offset]&0xc0u)!=0x80u;
}
amdt_status amdt_selection_init(const amdt_document *d, amdt_caret a,
                                amdt_caret b, amdt_selection *out)
{
    if (!out) return AMDT_INVALID_ARGUMENT;
    memset(out,0,sizeof(*out));
    if (!d || !valid_caret(d,a) || !valid_caret(d,b)) return AMDT_INVALID_ARGUMENT;
    out->document=d;
    if (before(b,a)) { out->start=b; out->end=a; }
    else { out->start=a; out->end=b; }
    return AMDT_OK;
}
amdt_status amdt_selection_all(const amdt_document *d, amdt_selection *out)
{
    amdt_caret first={AMDT_NONE,0},last={AMDT_NONE,0};
    const amdt_node *n;
    uint32_t i,len;
    if (!d || !out) return AMDT_INVALID_ARGUMENT;
    memset(out,0,sizeof(*out));
    for (i=0;(n=amdt_get_node(d,i))!=NULL;++i) {
        if (!(len=leaf_length(n)) || n->kind==AMDT_IMAGE) continue;
        if (first.node==AMDT_NONE) first.node=i;
        last.node=i; last.offset=len;
    }
    return first.node==AMDT_NONE ? AMDT_OK : amdt_selection_init(d,first,last,out);
}
int amdt_selection_valid(const amdt_document *d, const amdt_selection *r)
{
    return d && r && r->document==d && valid_caret(d,r->start) &&
        valid_caret(d,r->end) && !before(r->end,r->start);
}
int amdt_selection_intersects(const amdt_selection *r,uint32_t node,uint32_t start,uint32_t end)
{
    amdt_caret a={node,start},b={node,end};
    return r && start<end && before(r->start,r->end) &&
        before(a,r->end) && before(r->start,b);
}
typedef struct { char *dest; size_t length; int gap; } writer;
static int put(writer *w,const char *s,size_t n)
{
    if (n>SIZE_MAX-1-w->length) return 0;
    if (w->dest && n) memcpy(w->dest+w->length,s,n);
    w->length+=n;
    return 1;
}
static int flush_gap(writer *w)
{
    if (!w->gap) return 1;
    w->gap=0; return put(w," ",1);
}
static int whitespace(unsigned char c)
{ return c==' ' || c=='\t' || c=='\r' || c=='\n' || c=='\f' || c=='\v'; }
static int block_kind(amdt_kind k)
{
    return k==AMDT_PARAGRAPH || k==AMDT_HEADING || k==AMDT_CODE_BLOCK ||
        k==AMDT_HTML_BLOCK || k==AMDT_TABLE_HEADER || k==AMDT_TABLE_CELL || k==AMDT_LIST_ITEM;
}
static uint32_t enclosing(const amdt_document *d,uint32_t i)
{
    const amdt_node *n;
    while ((n=amdt_get_node(d,i))!=NULL) {
        if (block_kind(n->kind)) return i;
        i=n->parent;
    }
    return AMDT_NONE;
}
static int cells(const amdt_node *n)
{ return n && (n->kind==AMDT_TABLE_HEADER || n->kind==AMDT_TABLE_CELL); }
static int copy_range(const amdt_document *d,const amdt_selection *r,writer *w)
{
    uint32_t i,block=enclosing(d,r->start.node);
    if (!before(r->start,r->end)) return 1;
    for (i=r->start.node;;++i) {
        const amdt_node *n=amdt_get_node(d,i);
        uint32_t len=leaf_length(n);
        if (len) {
            uint32_t a=i==r->start.node?r->start.offset:0;
            uint32_t b=i==r->end.node?r->end.offset:len;
            uint32_t current=enclosing(d,i);
            const amdt_node *owner=amdt_get_node(d,current);
            if (block!=AMDT_NONE && block!=current) {
                const amdt_node *prev=amdt_get_node(d,block);
                w->gap=0;
                if (!put(w,cells(prev)&&cells(owner)&&prev->parent==owner->parent?"\t":"\n",1))
                    return 0;
            }
            block=current;
            if (a<b) {
                if (n->kind==AMDT_HARD_BREAK) {
                    w->gap=0; if (!put(w,"\n",1)) return 0;
                } else if (n->kind==AMDT_SOFT_BREAK) w->gap=1;
                else if (n->kind==AMDT_IMAGE) {} /* no text */
                else {
                    amdt_view v=amdt_string(d,n->text);
                    if (n->kind==AMDT_CODE_TEXT || (owner && owner->kind==AMDT_HTML_BLOCK)) {
                        if (!flush_gap(w) || !put(w,v.data+a,b-a)) return 0;
                    } else {
                        uint32_t j;
                        for (j=a;j<b;++j) {
                            if (whitespace((unsigned char)v.data[j])) w->gap=1;
                            else if (!flush_gap(w) || !put(w,v.data+j,1)) return 0;
                        }
                    }
                }
            }
        } else if (cells(n) && i!=r->end.node && cells(amdt_get_node(d,block))) {
            /* Include intervening empty cells. Nonempty next cell will use
             * this block ID instead of emitting its separator a second time. */
            const amdt_node *prev=amdt_get_node(d,block);
            w->gap=0;
            if (!put(w,prev->parent==n->parent?"\t":"\n",1)) return 0;
            block=i;
        }
        if (i==r->end.node) break;
    }
    return flush_gap(w);
}
static int copy_code(const amdt_document *d,uint32_t block,writer *w)
{
    uint32_t i;
    const amdt_node *n=amdt_get_node(d,block);
    for (i=n->first_child;i!=AMDT_NONE;i=n->next_sibling) {
        amdt_view v;
        n=amdt_get_node(d,i);
        if (!n || n->kind!=AMDT_CODE_TEXT) return 0;
        v=amdt_string(d,n->text);
        if (!put(w,v.data,v.length)) return 0;
    }
    return 1;
}
amdt_status amdt_selection_copy(const amdt_document *d,const amdt_selection *r,
                                char *buf,size_t cap,size_t *length)
{
    writer w={NULL,0,0};
    if (!length) return AMDT_INVALID_ARGUMENT;
    *length=0;
    if (!amdt_selection_valid(d,r)) return AMDT_INVALID_ARGUMENT;
    if (!copy_range(d,r,&w)) return AMDT_LIMIT;
    *length=w.length;
    if (!buf) return AMDT_OK;
    if (cap<=w.length) return AMDT_LIMIT;
    w.dest=buf; w.length=0; w.gap=0;
    if (!copy_range(d,r,&w)) return AMDT_LIMIT;
    buf[w.length]=0;
    return AMDT_OK;
}
amdt_status amdt_code_copy(const amdt_document *d,uint32_t block,
                          char *buf,size_t cap,size_t *length)
{
    const amdt_node *n=amdt_get_node(d,block);
    writer w={NULL,0,0};
    if (!length) return AMDT_INVALID_ARGUMENT;
    *length=0;
    if (!n || n->kind!=AMDT_CODE_BLOCK) return AMDT_INVALID_ARGUMENT;
    if (!copy_code(d,block,&w)) return AMDT_LIMIT;
    *length=w.length;
    if (!buf) return AMDT_OK;
    if (cap<=w.length) return AMDT_LIMIT;
    w.dest=buf; w.length=0;
    if (!copy_code(d,block,&w)) return AMDT_LIMIT;
    buf[w.length]=0;
    return AMDT_OK;
}

/* ---- search ---- */

static uint32_t scalar(const char *text,size_t length,uint32_t *used)
{
    const unsigned char *s=(const unsigned char *)text;
    uint32_t c=s[0],n=c<0x80?1:c<0xe0?2:c<0xf0?3:4,i;
    if (n>length) n=(uint32_t)length; /* cannot happen in a document */
    if (n>1) c&=0x7fu>>n;
    for (i=1;i<n;++i) c=c<<6|(s[i]&63u);
    *used=n; return c;
}
static uint32_t fold(uint32_t c)
{
    if (c<0x80) return c>='A' && c<='Z'?c+32:c<=' '?' ':c;
    if (c==0xa0) return ' ';
    if (c>=0xc0 && c<=0xde && c!=0xd7) return c+32;
    if (c>=0x100 && c<=0x17f) {
        if (c==0x178) return 0xff;
        if (c==0x130 || c==0x131 || c==0x138 || c==0x149 || c==0x17f) return c;
        return (c>=0x139 && c<=0x148) || c>=0x179?c+(c&1u):c|1u;
    }
    if (c>=0x391 && c<=0x3ab) return c+32;
    if (c==0x386) return 0x3ac;
    if (c>=0x388 && c<=0x38a) return c+37;
    if (c==0x38c) return 0x3cc;
    if (c==0x38e || c==0x38f) return c+63;
    if (c==0x3c2) return 0x3c3;
    if (c>=0x410 && c<=0x42f) return c+32;
    if (c>=0x400 && c<=0x40f) return c+80;
    if (c>=0x2010 && c<=0x2015) return '-';
    if (c>=0x2018 && c<=0x201b) return '\'';
    if (c>=0x201c && c<=0x201f) return '"';
    return c;
}
/* The character at a caret, which moves behind it; 0 at the end of the block. */
static uint32_t next_character(const amdt_document *d,uint32_t block,amdt_caret *at)
{
    const amdt_node *n=amdt_get_node(d,at->node);
    amdt_view v;
    uint32_t used,c;
    while (at->offset>=leaf_length(n)) {
        ++at->node; at->offset=0;
        n=amdt_get_node(d,at->node);
        if (!n) return 0;
        if (leaf_length(n) && enclosing(d,at->node)!=block) return 0;
    }
    if (n->kind==AMDT_SOFT_BREAK || n->kind==AMDT_HARD_BREAK) { at->offset=1; return ' '; }
    if (n->kind==AMDT_IMAGE) { at->offset=1; return 0xfffc; } /* no text, but not nothing */
    v=amdt_string(d,n->text);
    c=fold(scalar(v.data+at->offset,v.length-at->offset,&used));
    at->offset+=used; return c?c:' ';
}
static int matches(const amdt_document *d,amdt_caret at,const uint32_t *want,uint32_t count,amdt_caret *end)
{
    uint32_t block=enclosing(d,at.node),i,c=0;
    int ahead=0; /* c is read already */
    for (i=0;i<count;++i) {
        if (!ahead) c=next_character(d,block,&at);
        ahead=0;
        if (c!=want[i]) return 0;
        if (c!=' ') continue;
        while ((c=next_character(d,block,&at))==' ') {}
        ahead=1;
    }
    *end=at; return 1; /* the last one is no space */
}
amdt_status amdt_search(const amdt_document *d,const char *text,size_t length,
                        const amdt_selection *from,int direction,amdt_selection *out,int *wrapped)
{
    uint32_t want[AMDT_SEARCH_LIMIT],count=0,used,i;
    amdt_caret start,end,near_start,near_end,far_start,far_end;
    const amdt_node *n;
    int near=0,far=0;
    if (!d || !text || !from || !out || !wrapped || (direction!=1 && direction!=-1)) return AMDT_INVALID_ARGUMENT;
    memset(out,0,sizeof(*out)); *wrapped=0;
    while (length) {
        uint32_t c=fold(scalar(text,length,&used));
        text+=used; length-=used;
        if (c==' ' && (!count || want[count-1]==' ')) continue;
        if (count==AMDT_SEARCH_LIMIT) return AMDT_LIMIT;
        want[count++]=c;
    }
    if (count && want[count-1]==' ') --count;
    if (!count) return AMDT_OK;
    for (i=0;(n=amdt_get_node(d,i))!=NULL && !(near && direction>0);++i) {
        amdt_view v;
        if (n->kind!=AMDT_TEXT && n->kind!=AMDT_CODE_TEXT && n->kind!=AMDT_HTML_TEXT) continue;
        v=amdt_string(d,n->text);
        for (start.node=i,start.offset=0;start.offset<v.length;start.offset+=used) {
            uint32_t c=scalar(v.data+start.offset,v.length-start.offset,&used);
            int here;
            if (fold(c)!=want[0]) continue;
            here=direction>0?!before(start,from->end):before(start,from->start);
            if (!here && far && direction>0) continue;
            if (!matches(d,start,want,count,&end)) continue;
            if (direction<0 && before(from->start,end)) here=0;
            if (here) { near_start=start; near_end=end; near=1; if (direction>0) break; }
            else { far_start=start; far_end=end; far=1; }
        }
    }
    if (near) return amdt_selection_init(d,near_start,near_end,out);
    if (!far) return AMDT_OK;
    *wrapped=1; return amdt_selection_init(d,far_start,far_end,out);
}
