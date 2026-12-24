#include "amdt_action.h"
#include "amdt_picture.h"
#include "amdt_textrows.h"
#include <string.h>

#define ANCHOR_LIMIT 1024u
static amdt_action none(void)
{
    amdt_action a={NULL,AMDT_NONE,AMDT_ACTION_NONE};
    return a;
}
amdt_action amdt_action_for_node(const amdt_document *d,uint32_t id)
{
    amdt_action a=none();
    const amdt_node *n=amdt_get_node(d,id);
    if(!n) return a;
    if(n->kind==AMDT_LINK) a.kind=AMDT_ACTION_LINK;
    else if(n->kind==AMDT_CODE_BLOCK) a.kind=AMDT_ACTION_COPY_CODE;
    else return a;
    a.document=d; a.node=id;
    return a;
}
amdt_action amdt_action_at(const amdt_layout *l,uint32_t x,uint32_t y)
{
    uint32_t lo=0,hi=amdt_layout_line_count(l);
    const amdt_document *doc=amdt_layout_document(l);
    const amdt_line *line;
    const amdt_fragment *f;
    if(!doc) return none();
    while(lo<hi) {
        uint32_t mid=lo+(hi-lo)/2;
        if(amdt_layout_line(l,mid)->y<=y) lo=mid+1;
        else hi=mid;
    }
    if(!lo) return none();
    line=amdt_layout_line(l,lo-1);
    if((uint64_t)y>=(uint64_t)line->y+line->ascent+line->descent) return none();
    if((line->flags&AMDT_LINE_CODE_HEADER) && line->action_width &&
       x>=(uint64_t)line->x+line->width-line->action_width &&
       x<(uint64_t)line->x+line->width)
        return amdt_action_for_node(doc,line->block);
    f=amdt_layout_fragment(l,amdt_layout_hit(l,x,y));
    if(f && f->link!=AMDT_NONE) return amdt_action_for_node(doc,f->link);
    return none();
}
static int valid(amdt_action a)
{
    amdt_action b=amdt_action_for_node(a.document,a.node);
    return a.kind!=AMDT_ACTION_NONE && a.kind==b.kind;
}
amdt_action amdt_action_click(amdt_action a,amdt_action b,int dragged)
{
    if(dragged || !valid(a) || a.kind!=b.kind || a.document!=b.document || a.node!=b.node)
        return none();
    return a;
}
amdt_status amdt_action_copy_code(const amdt_document *d,amdt_action a,
                                 char *buf,size_t cap,size_t *len)
{
    if(len) *len=0;
    if(!d || a.document!=d || a.kind!=AMDT_ACTION_COPY_CODE || !valid(a))
        return AMDT_INVALID_ARGUMENT;
    return amdt_code_copy(d,a.node,buf,cap,len);
}
static unsigned char lower(unsigned char c)
{ return c>='A'&&c<='Z'?(unsigned char)(c+'a'-'A'):c; }
static int begins(amdt_view v,const char *prefix)
{
    size_t i,n=strlen(prefix);
    if(v.length<n) return 0;
    for(i=0;i<n;++i) if(lower((unsigned char)v.data[i])!=(unsigned char)prefix[i]) return 0;
    return 1;
}
static int hex(unsigned char c)
{
    c=lower(c);
    if(c>='0'&&c<='9') return c-'0';
    if(c>='a'&&c<='f') return c-'a'+10;
    return -1;
}
/* No control bytes, spaces, backslashes, malformed percent escapes or
 * escaped control bytes. Encoded spaces are allowed for host resolution. */
static int target_chars(amdt_view v)
{
    size_t i;
    for(i=0;i<v.length;++i) {
        unsigned char c=(unsigned char)v.data[i];
        if(c<=32 || c==127 || c=='\\' || c=='"' || c=='\'' || c=='<' || c=='>' || c=='`') return 0;
        if(c=='%') {
            int a,b;
            if(v.length-i<3 || (a=hex((unsigned char)v.data[i+1]))<0 ||
                (b=hex((unsigned char)v.data[i+2]))<0) return 0;
            c=(unsigned char)(16*a+b);
            if(c<32 || c==127 || c=='\\' || c=='"' || c=='\'' || c=='<' || c=='>' || c=='`') return 0;
            i+=2;
        }
    }
    return 1;
}
static int external_http(amdt_view v,size_t start)
{
    size_t i=start;
    /* Candidate only: nonempty authority and no userinfo. Full host/port
     * parsing, browser choice, permissions and user confirmation are native. */
    while(i<v.length && v.data[i]!='/' && v.data[i]!='?' && v.data[i]!='#') {
        if(v.data[i]=='@' || v.data[i]=='%') return 0;
        ++i;
    }
    return i>start;
}
static int decode_fragment(amdt_view v,char *out,size_t *length)
{
    size_t i,j=0;
    for(i=1;i<v.length;++i) {
        unsigned char c=(unsigned char)v.data[i];
        if(j>=ANCHOR_LIMIT) return 0;
        if(c=='%') {
            /* target_chars already validated the entire input. */
            c=(unsigned char)(16*hex((unsigned char)v.data[i+1])+hex((unsigned char)v.data[i+2]));
            i+=2;
        }
        out[j++]=(char)c;
    }
    *length=j;
    return 1;
}
static int space(unsigned char c)
{ return c==' '||c=='\t'||c=='\r'||c=='\n'||c=='\f'||c=='\v'; }
/* Collect heading text from its contiguous preorder subtree. No allocation,
 * no arbitrary HTML anchors, no script execution. UTF-8 stays intact;
 * non-ASCII case folding is intentionally deferred to Unicode support. */
static int heading_slug(const amdt_document *d,uint32_t id,char *out,size_t *length)
{
    const amdt_node *root=amdt_get_node(d,id);
    uint32_t next=id+1,stop=root->next_sibling;
    size_t used=0;
    int gap=0;
    /* Last child of a parent may not have a next sibling. Find the first
     * following node of an ancestor, otherwise end of document. */
    while(stop==AMDT_NONE) {
        if(root->parent==AMDT_NONE) { stop=amdt_node_count(d); break; }
        root=amdt_get_node(d,root->parent); stop=root->next_sibling;
    }
    for(;next<stop;++next) {
        const amdt_node *n=amdt_get_node(d,next);
        amdt_view v;
        size_t i;
        if(n->kind==AMDT_SOFT_BREAK || n->kind==AMDT_HARD_BREAK) { gap=used!=0; continue; }
        if(n->kind!=AMDT_TEXT && n->kind!=AMDT_CODE_TEXT) continue;
        if(amdt_get_node(d,n->parent)->footnote) continue; /* the mark of a note */
        v=amdt_string(d,n->text);
        for(i=0;i<v.length;++i) {
            unsigned char c=lower((unsigned char)v.data[i]);
            if(space(c)) { gap=used!=0; continue; }
            if(!((c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-'||c=='_'||c>=128)) continue;
            if(gap) {
                if(used>=ANCHOR_LIMIT) return 0;
                out[used++]='-'; gap=0;
            }
            if(used>=ANCHOR_LIMIT) return 0;
            out[used++]=(char)c;
        }
    }
    *length=used; return 1;
}
uint32_t amdt_action_heading(const amdt_document *d,amdt_view v)
{
    char target[ANCHOR_LIMIT],slug[ANCHOR_LIMIT];
    size_t n,m;
    uint32_t j;
    if(!d || !v.length || v.data[0]!='#' || !target_chars(v)) return AMDT_NONE;
    if(v.length==1) return 0;
    if(!decode_fragment(v,target,&n)) return AMDT_NONE;
    for(j=1;j<amdt_node_count(d);++j)
        if(amdt_get_node(d,j)->kind==AMDT_HEADING && heading_slug(d,j,slug,&m) &&
           m==n && !memcmp(target,slug,n)) return j;
    return AMDT_NONE;
}
static amdt_status navigation(const amdt_document *d,uint32_t node,amdt_navigation *out)
{
    amdt_view v;
    size_t i;
    v=amdt_string(d,amdt_get_node(d,node)->target); out->target=v; out->document=d;
    if(amdt_get_node(d,node)->footnote) {
        out->anchor=amdt_get_node(d,node)->leads_to;
        out->kind=out->anchor==AMDT_NONE?AMDT_NAV_MISSING_ANCHOR:AMDT_NAV_ANCHOR;
        return AMDT_OK;
    }
    if(!v.length || !target_chars(v)) return AMDT_OK;
    if(v.data[0]=='#') {
        out->anchor=amdt_action_heading(d,v);
        out->kind=out->anchor==AMDT_NONE?AMDT_NAV_MISSING_ANCHOR:AMDT_NAV_ANCHOR;
        return AMDT_OK;
    }
    if(begins(v,"http://")) { if(external_http(v,7)) out->kind=AMDT_NAV_EXTERNAL; return AMDT_OK; }
    if(begins(v,"https://")) { if(external_http(v,8)) out->kind=AMDT_NAV_EXTERNAL; return AMDT_OK; }
    if(begins(v,"mailto:")) { if(v.length>7 && v.data[7]!='?' && v.data[7]!='#') out->kind=AMDT_NAV_EXTERNAL; return AMDT_OK; }
    /* Reject absolute/network paths, unknown explicit schemes and encoded
     * scheme separators in the first path component. Other relative targets
     * still require a native base/document resolver and access policy. */
    if(v.data[0]=='/') return AMDT_OK;
    for(i=0;i<v.length && v.data[i]!='/' && v.data[i]!='?' && v.data[i]!='#';++i) {
        if(v.data[i]==':') return AMDT_OK;
        if(v.data[i]=='%' && i+2<v.length) {
            unsigned char c=(unsigned char)(16*hex((unsigned char)v.data[i+1])+hex((unsigned char)v.data[i+2]));
            if(c==':' || c=='/' || c=='\\') return AMDT_OK;
        }
    }
    out->kind=AMDT_NAV_RELATIVE;
    return AMDT_OK;
}
amdt_status amdt_action_navigation(const amdt_document *d,amdt_action a,amdt_navigation *out)
{
    if(!out) return AMDT_INVALID_ARGUMENT;
    memset(out,0,sizeof(*out)); out->anchor=AMDT_NONE;
    if(!d || a.document!=d || a.kind!=AMDT_ACTION_LINK || !valid(a)) return AMDT_INVALID_ARGUMENT;
    return navigation(d,a.node,out);
}
amdt_status amdt_picture_navigation(const amdt_document *d,uint32_t image,amdt_navigation *out)
{
    const amdt_node *n=amdt_get_node(d,image);
    if(!out) return AMDT_INVALID_ARGUMENT;
    memset(out,0,sizeof(*out)); out->anchor=AMDT_NONE;
    if(!n || n->kind!=AMDT_IMAGE) return AMDT_INVALID_ARGUMENT;
    return navigation(d,image,out);
}
/* A name being made: `root` is behind the ':', `n` at the end. */
typedef struct { char *out; size_t capacity,root,n; } path;
static int path_up(path *p)
{
    if(p->n==p->root) return 0;
    while(p->n>p->root && p->out[p->n-1]!='/') --p->n;
    if(p->n>p->root) --p->n;
    return 1;
}
static int path_add(path *p,const char *name,size_t length)
{
    size_t slash=p->n>p->root;
    if(length+slash>=p->capacity-p->n) return 0;
    if(slash) p->out[p->n++]='/';
    memcpy(p->out+p->n,name,length); p->n+=length;
    return 1;
}
amdt_status amdt_action_path(const amdt_navigation *nav,const char *document,int latin1,
                             char *out,size_t cap,amdt_view *fragment)
{
    char name[256],plain[2*sizeof(name)];
    const char *colon,*from,*slash;
    amdt_view v;
    path p;
    size_t i,end,n;
    if(!nav || nav->kind!=AMDT_NAV_RELATIVE || !document || !out || !cap || !fragment) return AMDT_INVALID_ARGUMENT;
    colon=strchr(document,':'); v=nav->target;
    if(!colon || colon==document || !target_chars(v)) return AMDT_INVALID_ARGUMENT;
    p.out=out; p.capacity=cap; p.root=p.n=(size_t)(colon+1-document);
    if(p.n>=cap) return AMDT_LIMIT;
    memcpy(out,document,p.n);
    for(from=colon+1;(slash=strchr(from,'/'))!=NULL;from=slash+1) {
        if(slash==from) { if(!path_up(&p)) return AMDT_INVALID_ARGUMENT; }
        else if(!path_add(&p,from,(size_t)(slash-from))) return AMDT_LIMIT;
    }
    for(end=0;end<v.length && v.data[end]!='#';++end) {}
    fragment->data=v.data+end; fragment->length=v.length-end;
    for(i=0;i<end && v.data[i]!='?';++i) {}
    end=i;
    if(!end) return AMDT_INVALID_ARGUMENT;
    for(i=0;i<end;++i) {
        for(n=0;i<end && v.data[i]!='/';++i) {
            unsigned char c=(unsigned char)v.data[i];
            if(c=='%') { c=(unsigned char)(16*hex((unsigned char)v.data[i+1])+hex((unsigned char)v.data[i+2])); i+=2; }
            if(c<32 || c==':' || c=='/') return AMDT_INVALID_ARGUMENT;
            if(n==sizeof(name)) return AMDT_LIMIT;
            name[n++]=(char)c;
        }
        if(!n || (n==1 && name[0]=='.')) continue;
        if(n==2 && name[0]=='.' && name[1]=='.') { if(!path_up(&p)) return AMDT_INVALID_ARGUMENT; continue; }
        if(latin1) n=amdt_text_latin1(name,n,plain);
        if(!path_add(&p,latin1?plain:name,n)) return AMDT_LIMIT;
    }
    out[p.n]=0; return AMDT_OK;
}
static int plain_in_address(unsigned char c)
{
    return (c>='a'&&c<='z') || (c>='A'&&c<='Z') || (c>='0'&&c<='9') ||
           (c && strchr("-._~/?#[]@!&()+,;=:%",c)!=NULL);
}
amdt_status amdt_action_address(const amdt_navigation *nav,char *out,size_t cap,size_t *length)
{
    static const char digits[]="0123456789ABCDEF";
    amdt_view v;
    size_t i,n=0;
    int mail;
    if(length) *length=0;
    if(!nav || !length || nav->kind!=AMDT_NAV_EXTERNAL) return AMDT_INVALID_ARGUMENT;
    v=nav->target; mail=begins(v,"mailto:");
    if(!target_chars(v)) return AMDT_INVALID_ARGUMENT;
    for(i=0;i<v.length;++i) {
        unsigned char c=(unsigned char)v.data[i],d=c;
        if(c=='%') d=(unsigned char)(16*hex((unsigned char)v.data[i+1])+hex((unsigned char)v.data[i+2]));
        if(mail && (d=='*' || d=='$' || d=='|')) return AMDT_INVALID_ARGUMENT;
        n+=plain_in_address(c)?1:3;
        if(n>AMDT_ADDRESS_LIMIT) return AMDT_LIMIT;
    }
    *length=n;
    if(!out) return AMDT_OK;
    if(cap<=n) return AMDT_LIMIT;
    for(i=0,n=0;i<v.length;++i) {
        unsigned char c=(unsigned char)v.data[i];
        if(plain_in_address(c)) { out[n++]=(char)c; continue; }
        out[n++]='%'; out[n++]=digits[c>>4]; out[n++]=digits[c&15];
    }
    out[n]=0;
    return AMDT_OK;
}
const char *amdt_action_refusal(const amdt_navigation *nav)
{
    size_t n;
    if(!nav || !nav->document) return NULL;
    switch(nav->kind) {
    case AMDT_NAV_ANCHOR: case AMDT_NAV_RELATIVE: return NULL;
    case AMDT_NAV_MISSING_ANCHOR: return "no heading has this name";
    case AMDT_NAV_EXTERNAL:
        switch(amdt_action_address(nav,NULL,0,&n)) {
        case AMDT_OK: return NULL;
        case AMDT_LIMIT: return "the address is too long";
        default: return "the address is not safe to pass on";
        }
    default: return nav->target.length?"this kind of address is not allowed":"it has no address";
    }
}
size_t amdt_action_describe(const amdt_document *doc,uint32_t node,char *out,size_t cap)
{
    amdt_action a=amdt_action_for_node(doc,node);
    amdt_view v={"Copy this code",14};
    size_t i=0,n=0,count;
    char bytes[4];
    if(!cap) return 0;
    if(a.kind==AMDT_ACTION_LINK) {
        static const char prefix[]="Link: ";
        v=amdt_string(doc,amdt_get_node(doc,node)->target);
        for(;n+1<cap && prefix[n];++n) out[n]=prefix[n];
    }
    else if(a.kind!=AMDT_ACTION_COPY_CODE) v.length=0;
    while(i<v.length) {
        i+=amdt_text_unit(v.data+i,v.length-i,bytes,&count);
        if(n+count>=cap) break;
        memcpy(out+n,bytes,count); n+=count;
    }
    out[n]=0; return n;
}
int amdt_action_anchor_y(const amdt_layout *l,const amdt_navigation *nav,uint32_t *y)
{
    uint32_t i;
    if(!l || !nav || !y || nav->kind!=AMDT_NAV_ANCHOR ||
       nav->document!=amdt_layout_document(l)) return 0;
    if(nav->anchor==0) { *y=0; return 1; }
    for(i=0;i<amdt_layout_line_count(l);++i) {
        const amdt_line *line=amdt_layout_line(l,i);
        if(line->block==nav->anchor) { *y=line->y; return 1; }
    }
    return 0;
}
