#include "amdt_cairo_bidi_page.h"
#include "amdt_cairo_bidi_internal.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#define VIEW_LIMIT 4096u
#define DEPTH_LIMIT 128u
#define DECOR_LIMIT 4096u
#define COLUMN_LIMIT 64u
#define GAP 10u
#define CELL_PAD 6u
#define MIN_CELL 80u
#define PAGE_LIMIT AMDT_BIDI_PAGE_EXTENT_LIMIT

typedef struct {
    amdt_bidi_page_box box;
    amdt_display *display;
    amdt_cairo_bidi_scope *scope;
    amdt_bidi_literal *literal;
    uint32_t fit;
} entry;
typedef enum { DEC_RULE,DEC_QUOTE,DEC_MARKER } decor_kind;
typedef struct {
    decor_kind kind;
    uint32_t x,y,width,height;
    char marker[24];
} decor;
struct amdt_cairo_bidi_page {
    const amdt_document *doc;
    amdt_cairo_fonts fonts;
    entry *entries;
    decor *decorations;
    uint32_t count,capacity,decor_count,decor_capacity,width,height,right;
    amdt_bidi_page_stats stats;
    amdt_bidi_page_options opt;
};
static uint32_t min(uint32_t a,uint32_t b) { return a<b?a:b; }
static uint32_t max(uint32_t a,uint32_t b) { return a>b?a:b; }
static uint32_t ceil_px(uint32_t x) { return (uint32_t)(((uint64_t)x+63u)/64u); }
static uint32_t available(const amdt_cairo_bidi_page *p,uint32_t x)
{ return p->right>x?p->right-x:1; }
static int cancelled(const amdt_cairo_bidi_page *p)
{ return p->opt.cancel && p->opt.cancel(p->opt.cancel_context); }
static int before(amdt_caret a,amdt_caret b)
{ return a.node<b.node || (a.node==b.node && a.offset<b.offset); }
static amdt_status extent(amdt_cairo_bidi_page *p,uint32_t x,uint32_t w,uint32_t y,uint32_t h)
{
    if(x>PAGE_LIMIT || w>PAGE_LIMIT-x || y>PAGE_LIMIT || h>PAGE_LIMIT-y) return AMDT_LIMIT;
    p->width=max(p->width,x+w); p->height=max(p->height,y+h); return AMDT_OK;
}
void amdt_bidi_page_options_init(amdt_bidi_page_options *o)
{
    if(!o) return;
    memset(o,0,sizeof(*o)); o->max_scopes=AMDT_BIDI_PAGE_SCOPE_LIMIT;
    o->max_lines=AMDT_BIDI_PAGE_LINE_LIMIT; o->max_glyphs=AMDT_BIDI_PAGE_GLYPH_LIMIT;
    o->max_probes=AMDT_BIDI_PAGE_PROBE_LIMIT; o->max_probe_bytes=AMDT_BIDI_PAGE_BYTE_BUDGET;
    o->max_literal_bytes=AMDT_BIDI_PAGE_LITERAL_BYTE_LIMIT; o->max_literal_fragments=AMDT_BIDI_PAGE_LITERAL_FRAGMENT_LIMIT;
}
void amdt_cairo_bidi_page_free(amdt_cairo_bidi_page *p)
{
    uint32_t i;
    if(!p) return;
    for(i=0;i<p->count;i++) {
        amdt_cairo_bidi_scope_free(p->entries[i].scope);
        amdt_bidi_literal_free(p->entries[i].literal);
        amdt_display_free(p->entries[i].display);
    }
    free(p->entries); free(p->decorations); free(p);
}
uint32_t amdt_cairo_bidi_page_width(const amdt_cairo_bidi_page *p) { return p?p->width:0; }
uint32_t amdt_cairo_bidi_page_height(const amdt_cairo_bidi_page *p) { return p?p->height:0; }
uint32_t amdt_cairo_bidi_page_count(const amdt_cairo_bidi_page *p) { return p?p->count:0; }
const amdt_bidi_page_box *amdt_cairo_bidi_page_box(const amdt_cairo_bidi_page *p,uint32_t i)
{ return p && i<p->count?&p->entries[i].box:NULL; }
amdt_bidi_page_stats amdt_cairo_bidi_page_statistics(const amdt_cairo_bidi_page *p)
{ amdt_bidi_page_stats z={0}; return p?p->stats:z; }
static amdt_status reserve_entry(amdt_cairo_bidi_page *p,entry **out)
{
    entry *q;
    if(p->count>=p->opt.max_scopes) return AMDT_LIMIT;
    if(p->count==p->capacity) {
        uint32_t cap=min(p->opt.max_scopes,p->capacity?p->capacity*2:16);
        q=realloc(p->entries,(size_t)cap*sizeof(*q));
        if(!q) return AMDT_OUT_OF_MEMORY;
        p->entries=q; p->capacity=cap;
    }
    *out=&p->entries[p->count++]; memset(*out,0,sizeof(**out)); return AMDT_OK;
}
static amdt_status decoration(amdt_cairo_bidi_page *p,decor d)
{
    decor *q;
    if(p->decor_count==DECOR_LIMIT) return AMDT_LIMIT;
    if(p->decor_count==p->decor_capacity) {
        uint32_t cap=min(DECOR_LIMIT,p->decor_capacity?p->decor_capacity*2:16);
        q=realloc(p->decorations,(size_t)cap*sizeof(*q));
        if(!q) return AMDT_OUT_OF_MEMORY;
        p->decorations=q; p->decor_capacity=cap;
    }
    p->decorations[p->decor_count++]=d;
    return extent(p,d.x,d.width,d.y,d.height);
}
static amdt_status fit_entry(amdt_cairo_bidi_page *p,entry *e,uint32_t fit,amdt_alignment alignment)
{
    amdt_bidi_shape_analysis *a=NULL;
    amdt_bidi_wrap_options o;
    amdt_bidi_wrap_stats work;
    amdt_cairo_bidi_scope *scope=NULL;
    amdt_cairo_bidi_scope_stats stats;
    amdt_status s;
    if(cancelled(p)) return AMDT_CANCELLED;
    if(!fit || fit>VIEW_LIMIT) return AMDT_LIMIT;
    amdt_bidi_wrap_options_init(&o);
    o.cancel=p->opt.cancel; o.cancel_context=p->opt.cancel_context; o.alignment=alignment;
    o.max_lines=min(o.max_lines,p->opt.max_lines-p->stats.lines);
    o.max_glyphs=min(o.max_glyphs,p->opt.max_glyphs-p->stats.glyphs);
    o.max_probes=min(o.max_probes,p->opt.max_probes-p->stats.probes);
    o.max_probe_bytes=min(o.max_probe_bytes,p->opt.max_probe_bytes-p->stats.probe_bytes);
    if(!o.max_lines || !o.max_glyphs || !o.max_probes || !o.max_probe_bytes) return AMDT_LIMIT;
    s=amdt_bidi_shape_analyze(e->display,AMDT_BIDI_AUTO_LTR,&a);
    if(s==AMDT_OK) s=amdt_bidi_scope_build_content(a,&p->fonts,fit,&o,&scope);
    amdt_bidi_shape_analysis_free(a);
    if(s!=AMDT_OK) return s;
    work=amdt_bidi_scope_work(scope); stats=amdt_cairo_bidi_scope_statistics(scope);
    p->stats.lines+=stats.lines; p->stats.glyphs+=work.glyphs;
    p->stats.probes+=work.probes; p->stats.probe_bytes+=work.probe_bytes;
    amdt_cairo_bidi_scope_free(e->scope); e->scope=scope; e->fit=fit;
    e->box.geometry=amdt_cairo_bidi_scope_geometry(scope);
    e->box.width=max(fit,ceil_px(stats.content_width));
    e->box.height=max(1,ceil_px(stats.content_height));
    return AMDT_OK;
}
static amdt_status create_entry(amdt_cairo_bidi_page *p,uint32_t block,uint32_t group,
                                uint32_t fit,amdt_alignment alignment)
{
    amdt_display_options o;
    amdt_status s;
    entry *e;
    if(cancelled(p)) return AMDT_CANCELLED;
    s=reserve_entry(p,&e); if(s!=AMDT_OK) return s;
    e->box.block=block; e->box.group=group;
    amdt_display_options_init(&o); o.cancel=p->opt.cancel; o.cancel_context=p->opt.cancel_context;
    s=group==AMDT_NONE?amdt_display_build(p->doc,block,&o,&e->display):
                        amdt_display_build_group(p->doc,block,group,&o,&e->display);
    if(s!=AMDT_OK) return s;
    e->box.display=e->display;
    s=fit_entry(p,e,fit,alignment);
    if(s==AMDT_OK) p->stats.scopes++;
    return s;
}
static amdt_status flow_scope(amdt_cairo_bidi_page *p,uint32_t block,uint32_t group,
                              uint32_t x,uint32_t *y)
{
    amdt_status s=create_entry(p,block,group,available(p,x),AMDT_ALIGN_DEFAULT);
    entry *e;
    if(s!=AMDT_OK) return s;
    e=&p->entries[p->count-1]; e->box.x=x; e->box.y=*y;
    s=extent(p,x,e->box.width,*y,e->box.height+GAP);
    if(s==AMDT_OK) *y+=e->box.height+GAP;
    return s;
}
static amdt_status flow_literal(amdt_cairo_bidi_page *p,uint32_t block,uint32_t x,uint32_t *y)
{
    entry *e;
    amdt_bidi_literal_stats work;
    amdt_status s;
    if(cancelled(p)) return AMDT_CANCELLED;
    s=reserve_entry(p,&e); if(s!=AMDT_OK) return s;
    e->box.block=block; e->box.group=AMDT_NONE; e->box.x=x; e->box.y=*y;
    e->fit=available(p,x);
    s=amdt_bidi_literal_build(p->doc,block,&p->fonts,e->fit,
        p->opt.max_literal_bytes-p->stats.literal_bytes,
        p->opt.max_lines-p->stats.lines,
        p->opt.max_literal_fragments-p->stats.literal_fragments,
        p->opt.max_glyphs-p->stats.glyphs,p->opt.cancel,p->opt.cancel_context,&e->literal);
    if(s!=AMDT_OK) return s;
    work=amdt_bidi_literal_work(e->literal);
    e->box.literal=amdt_bidi_literal_layout(e->literal);
    e->box.width=max(e->fit,ceil_px(amdt_layout_width(e->box.literal)));
    e->box.height=max(1,ceil_px(amdt_layout_height(e->box.literal)));
    p->stats.lines+=work.lines; p->stats.glyphs+=work.glyphs;
    p->stats.literal_bytes+=work.bytes; p->stats.literal_fragments+=work.fragments;
    p->stats.literal_rtl_fragments+=work.rtl_fragments;
    p->stats.literal_escaped_fragments+=work.escaped_fragments;
    p->stats.scopes++; p->stats.literal_blocks++;
    s=extent(p,x,e->box.width,*y,e->box.height+GAP);
    if(s==AMDT_OK) *y+=e->box.height+GAP;
    return s;
}
/* Fixed nominal columns; expand independently for unsplittable overflow.
 * Refit at the final width so RTL and explicit alignments share geometry.
 * No cell may overlap its neighbor or silently lose advance boxes. */
static amdt_status table(amdt_cairo_bidi_page *p,uint32_t id,uint32_t x,uint32_t *y)
{
    const amdt_node *t=amdt_get_node(p->doc,id);
    uint32_t cols=t->table_columns,section,row,cell,c,begin=p->count,i,start;
    uint32_t widths[COLUMN_LIMIT],nominal,table_width=0;
    amdt_status s;
    if(!cols || cols>COLUMN_LIMIT) return AMDT_LIMIT;
    nominal=max(MIN_CELL,available(p,x)/cols);
    for(c=0;c<cols;c++) widths[c]=nominal;
    for(section=t->first_child;section!=AMDT_NONE;section=amdt_get_node(p->doc,section)->next_sibling) {
        const amdt_node *sec=amdt_get_node(p->doc,section);
        if(sec->kind!=AMDT_TABLE_HEAD && sec->kind!=AMDT_TABLE_BODY) return AMDT_RENDER_ERROR;
        for(row=sec->first_child;row!=AMDT_NONE;row=amdt_get_node(p->doc,row)->next_sibling) {
            const amdt_node *r=amdt_get_node(p->doc,row);
            if(r->kind!=AMDT_TABLE_ROW) return AMDT_RENDER_ERROR;
            c=0;
            for(cell=r->first_child;cell!=AMDT_NONE;cell=amdt_get_node(p->doc,cell)->next_sibling) {
                const amdt_node *n=amdt_get_node(p->doc,cell);
                if(c>=cols || (n->kind!=AMDT_TABLE_HEADER && n->kind!=AMDT_TABLE_CELL)) return AMDT_RENDER_ERROR;
                s=create_entry(p,cell,AMDT_NONE,nominal-2*CELL_PAD,n->alignment);
                if(s!=AMDT_OK) return s;
                widths[c]=max(widths[c],p->entries[p->count-1].box.width+2*CELL_PAD);
                c++;
            }
            if(c!=cols) return AMDT_RENDER_ERROR;
        }
    }
    for(c=0;c<cols;c++) {
        if(widths[c]-2*CELL_PAD>VIEW_LIMIT || widths[c]>PAGE_LIMIT-table_width) return AMDT_LIMIT;
        table_width+=widths[c];
    }
    for(i=begin;i<p->count;i++) {
        entry *e=&p->entries[i]; c=(i-begin)%cols;
        if(e->fit!=widths[c]-2*CELL_PAD) {
            s=fit_entry(p,e,widths[c]-2*CELL_PAD,amdt_get_node(p->doc,e->box.block)->alignment);
            if(s!=AMDT_OK) return s;
        }
        if(e->box.width>widths[c]-2*CELL_PAD) return AMDT_LIMIT;
    }
    for(start=begin;start<p->count;start+=cols) {
        uint32_t h=20,xx=x;
        for(c=0;c<cols;c++) h=max(h,p->entries[start+c].box.height+2*CELL_PAD);
        s=extent(p,x,table_width,*y,h); if(s!=AMDT_OK) return s;
        for(c=0;c<cols;c++) {
            amdt_bidi_page_box *b=&p->entries[start+c].box;
            b->cell_x=xx; b->cell_y=*y; b->cell_width=widths[c]; b->cell_height=h;
            b->x=xx+CELL_PAD; b->y=*y+CELL_PAD; xx+=widths[c];
        }
        *y+=h;
    }
    s=extent(p,x,table_width,*y,GAP); if(s==AMDT_OK) *y+=GAP;
    return s;
}
static amdt_status flow(amdt_cairo_bidi_page *,uint32_t,uint32_t,uint32_t *,uint32_t);
static amdt_status children(amdt_cairo_bidi_page *p,uint32_t parent,uint32_t x,uint32_t *y,uint32_t depth)
{
    const amdt_node *n=amdt_get_node(p->doc,parent);
    uint32_t i;
    for(i=n->first_child;i!=AMDT_NONE;i=amdt_get_node(p->doc,i)->next_sibling) {
        amdt_status s=flow(p,i,x,y,depth+1); if(s!=AMDT_OK) return s;
    }
    return AMDT_OK;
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
static amdt_status list(amdt_cairo_bidi_page *p,uint32_t id,uint32_t x,uint32_t *y,uint32_t depth)
{
    const amdt_node *n=amdt_get_node(p->doc,id);
    uint32_t item,ordinal=n->ordered_start;
    for(item=n->first_child;item!=AMDT_NONE;item=amdt_get_node(p->doc,item)->next_sibling) {
        const amdt_node *it=amdt_get_node(p->doc,item);
        decor d={0}; int len; uint32_t marker_w,marker_h,xx,i,group,start=*y;
        amdt_status s;
        if(it->kind!=AMDT_LIST_ITEM) return AMDT_RENDER_ERROR;
        if(depth>=DEPTH_LIMIT || cancelled(p)) return depth>=DEPTH_LIMIT?AMDT_LIMIT:AMDT_CANCELLED;
        if(it->task!=AMDT_NOT_TASK) len=snprintf(d.marker,sizeof(d.marker),"[%c]",it->task==AMDT_TASK_CHECKED?'x':' ');
        else if(n->kind==AMDT_ORDERED_LIST) len=snprintf(d.marker,sizeof(d.marker),"%lu.",(unsigned long)ordinal);
        else len=snprintf(d.marker,sizeof(d.marker),"-");
        if(len<0 || (size_t)len>=sizeof(d.marker)) return AMDT_LIMIT;
        s=amdt_bidi_label(p->fonts.regular,d.marker,NULL,0,0,&marker_w,&marker_h); if(s!=AMDT_OK) return s;
        xx=x+max(24,marker_w+8);
        d.kind=DEC_MARKER; d.x=x; d.y=start; d.width=xx-x-4; d.height=marker_h;
        s=decoration(p,d); if(s!=AMDT_OK) return s;
        group=amdt_display_next_group(p->doc,item,AMDT_NONE);
        i=it->first_child;
        while(i!=AMDT_NONE) {
            if(i==group) {
                s=flow_scope(p,item,group,xx,y);
                if(s!=AMDT_OK) return s;
                group=amdt_display_next_group(p->doc,item,group);
                /* Skip direct inline siblings; the next structural child
                 * starts a new block or separates another inline group. */
                do {
                    i=amdt_get_node(p->doc,i)->next_sibling;
                } while(i!=AMDT_NONE && inline_kind(amdt_get_node(p->doc,i)->kind));
            } else {
                s=flow(p,i,xx,y,depth+2); if(s!=AMDT_OK) return s;
                i=amdt_get_node(p->doc,i)->next_sibling;
            }
        }
        *y=max(*y,start+marker_h+GAP);
        s=extent(p,xx,0,*y,0); if(s!=AMDT_OK) return s;
        if(n->kind==AMDT_ORDERED_LIST && it->next_sibling!=AMDT_NONE) {
            if(ordinal==UINT32_MAX) return AMDT_LIMIT;
            ordinal++;
        }
    }
    return AMDT_OK;
}
static amdt_status flow(amdt_cairo_bidi_page *p,uint32_t id,uint32_t x,uint32_t *y,uint32_t depth)
{
    const amdt_node *n=amdt_get_node(p->doc,id);
    amdt_status s; decor d={0}; uint32_t start=*y;
    if(cancelled(p)) return AMDT_CANCELLED;
    if(depth>DEPTH_LIMIT || x>PAGE_LIMIT || *y>PAGE_LIMIT) return AMDT_LIMIT;
    if(!n) return AMDT_RENDER_ERROR;
    switch(n->kind) {
    case AMDT_PARAGRAPH: case AMDT_HEADING:
        return flow_scope(p,id,AMDT_NONE,x,y);
    case AMDT_QUOTE:
        s=children(p,id,x+18,y,depth); if(s!=AMDT_OK) return s;
        d.kind=DEC_QUOTE; d.x=x; d.y=start; d.width=2; d.height=*y-start;
        return decoration(p,d);
    case AMDT_UNORDERED_LIST: case AMDT_ORDERED_LIST:
        return list(p,id,x,y,depth);
    case AMDT_TABLE: return table(p,id,x,y);
    case AMDT_CODE_BLOCK: case AMDT_HTML_BLOCK: return flow_literal(p,id,x,y);
    case AMDT_RULE:
        d.kind=DEC_RULE; d.x=x; d.y=*y+5; d.width=available(p,x); d.height=1;
        s=decoration(p,d); if(s==AMDT_OK) *y+=GAP+6; return s;
    default: return AMDT_RENDER_ERROR; /* no silent skipping */
    }
}
amdt_status amdt_cairo_bidi_page_build(const amdt_document *doc,const amdt_cairo_fonts *fonts,
                                       uint32_t width,const amdt_bidi_page_options *options,
                                       amdt_cairo_bidi_page **out)
{
    amdt_cairo_bidi_page *p;
    uint32_t inset,y;
    amdt_status s;
    if(!out) return AMDT_INVALID_ARGUMENT;
    *out=NULL;
    if(!doc || !fonts || !fonts->regular || !width) return AMDT_INVALID_ARGUMENT;
    if(width>VIEW_LIMIT) return AMDT_LIMIT;
    p=calloc(1,sizeof(*p)); if(!p) return AMDT_OUT_OF_MEMORY;
    amdt_bidi_page_options_init(&p->opt); if(options) p->opt=*options;
    if(!p->opt.max_scopes || !p->opt.max_lines || !p->opt.max_glyphs || !p->opt.max_probes || !p->opt.max_probe_bytes ||
       p->opt.max_scopes>AMDT_BIDI_PAGE_SCOPE_LIMIT || p->opt.max_lines>AMDT_BIDI_PAGE_LINE_LIMIT ||
       p->opt.max_glyphs>AMDT_BIDI_PAGE_GLYPH_LIMIT || p->opt.max_probes>AMDT_BIDI_PAGE_PROBE_LIMIT ||
       p->opt.max_probe_bytes>AMDT_BIDI_PAGE_BYTE_BUDGET ||
       !p->opt.max_literal_bytes || p->opt.max_literal_bytes>AMDT_BIDI_PAGE_LITERAL_BYTE_LIMIT ||
       !p->opt.max_literal_fragments || p->opt.max_literal_fragments>AMDT_BIDI_PAGE_LITERAL_FRAGMENT_LIMIT) { amdt_cairo_bidi_page_free(p); return AMDT_INVALID_ARGUMENT; }
    p->doc=doc; p->fonts=*fonts; inset=min(12,width/4); y=inset; p->right=width-inset; p->width=p->right;
    s=cancelled(p)?AMDT_CANCELLED:children(p,0,inset,&y,0);
    if(s==AMDT_OK) {
        if(p->width>PAGE_LIMIT-inset || max(y,p->height)>PAGE_LIMIT-inset) s=AMDT_LIMIT;
        else { p->width=max(width,p->width+inset); p->height=max(y,p->height)+inset; }
    }
    if(s==AMDT_OK) *out=p; else amdt_cairo_bidi_page_free(p);
    return s;
}

amdt_status amdt_cairo_bidi_page_semantic(const amdt_cairo_bidi_page *p,amdt_bidi_page_position pos,amdt_caret *out)
{
    if(!p || pos.scope>=p->count) return AMDT_INVALID_ARGUMENT;
    if(p->entries[pos.scope].literal) return amdt_bidi_literal_semantic(p->entries[pos.scope].literal,pos.position,out);
    return amdt_bidi_geometry_semantic(p->entries[pos.scope].box.geometry,pos.position,out);
}
amdt_status amdt_cairo_bidi_page_selection(const amdt_cairo_bidi_page *p,amdt_bidi_page_position a,
                                           amdt_bidi_page_position b,amdt_selection *out)
{
    amdt_caret first,last;
    amdt_status s;
    if(!p || !out || a.scope>=p->count || b.scope>=p->count) return AMDT_INVALID_ARGUMENT;
    if(a.scope==b.scope && !p->entries[a.scope].literal)
        return amdt_bidi_geometry_selection(p->entries[a.scope].box.geometry,a.position,b.position,out);
    s=amdt_cairo_bidi_page_semantic(p,a,&first); if(s!=AMDT_OK) return s;
    s=amdt_cairo_bidi_page_semantic(p,b,&last); if(s!=AMDT_OK) return s;
    return amdt_selection_init(p->doc,first,last,out);
}
amdt_status amdt_cairo_bidi_page_find(const amdt_cairo_bidi_page *p,uint32_t block,uint32_t group,
                                      uint32_t offset,amdt_display_affinity affinity,amdt_bidi_page_position *out)
{
    uint32_t i,stop;
    if(!p || !out) return AMDT_INVALID_ARGUMENT;
    for(i=0;i<p->count;i++) {
        const amdt_bidi_page_box *b=&p->entries[i].box;
        if(b->block!=block || b->group!=group) continue;
        stop=amdt_bidi_geometry_find(b->geometry,offset,affinity,0);
        if(stop==AMDT_NONE) return AMDT_INVALID_ARGUMENT;
        *out=(amdt_bidi_page_position){i,{stop,affinity}}; return AMDT_OK;
    }
    return AMDT_INVALID_ARGUMENT;
}
amdt_status amdt_cairo_bidi_page_find_semantic(const amdt_cairo_bidi_page *p,amdt_caret caret,
                                               amdt_display_affinity affinity,amdt_bidi_page_position *out)
{
    uint32_t i,stop;
    if(!p || !out) return AMDT_INVALID_ARGUMENT;
    for(i=0;i<p->count;i++) {
        const entry *e=&p->entries[i];
        if(e->literal) stop=amdt_bidi_literal_find(e->literal,caret,affinity);
        else {
            uint32_t offset,first=0;
            stop=AMDT_NONE;
            if(amdt_display_from_semantic(e->display,caret,affinity,&offset)==AMDT_OK) {
                /* Only exact semantic endpoints qualify, not an omitted
                 * whitespace or an interior scalar of a shaped cluster. */
                while((stop=amdt_bidi_geometry_find(e->box.geometry,offset,affinity,first))!=AMDT_NONE) {
                    amdt_caret mapped;
                    amdt_bidi_visual_position v={stop,affinity};
                    if(amdt_bidi_geometry_semantic(e->box.geometry,v,&mapped)==AMDT_OK &&
                       mapped.node==caret.node && mapped.offset==caret.offset) break;
                    first=stop+1;
                }
            }
        }
        if(stop!=AMDT_NONE) {
            *out=(amdt_bidi_page_position){i,{stop,affinity}}; return AMDT_OK;
        }
    }
    return AMDT_INVALID_ARGUMENT;
}
static uint32_t entry_stops(const entry *e)
{
    return e->literal?amdt_bidi_literal_stop_count(e->literal):
                      amdt_bidi_geometry_stop_count(e->box.geometry);
}
static amdt_status entry_stop(const entry *e,uint32_t i,amdt_bidi_visual_stop *out,
                               uint32_t *y,uint32_t *height)
{
    const amdt_bidi_visual_stop *stop;
    const amdt_bidi_visual_line *line;
    if(e->literal) return amdt_bidi_literal_stop_at(e->literal,i,out,y,height);
    stop=amdt_bidi_geometry_stop(e->box.geometry,i);
    if(!stop) return AMDT_INVALID_ARGUMENT;
    line=amdt_bidi_geometry_line(e->box.geometry,stop->line);
    if(!line) return AMDT_INVALID_ARGUMENT;
    *out=*stop; *y=line->y; *height=line->height; return AMDT_OK;
}
static amdt_status position_at(const amdt_cairo_bidi_page *p,uint32_t scope,uint32_t index,
                                 int step,amdt_bidi_page_position *out)
{
    amdt_bidi_visual_stop stop;
    uint32_t y,h;
    uint8_t preferred=step>0?AMDT_VISUAL_AFTER:AMDT_VISUAL_BEFORE;
    amdt_status s=entry_stop(&p->entries[scope],index,&stop,&y,&h);
    if(s!=AMDT_OK) return s;
    if(!(stop.affinities&preferred))
        preferred=stop.affinities&AMDT_VISUAL_AFTER?AMDT_VISUAL_AFTER:AMDT_VISUAL_BEFORE;
    *out=(amdt_bidi_page_position){scope,{index,preferred==AMDT_VISUAL_AFTER?
                                               AMDT_DISPLAY_AFTER:AMDT_DISPLAY_BEFORE}};
    return AMDT_OK;
}
amdt_status amdt_cairo_bidi_page_edge(const amdt_cairo_bidi_page *p,int end,amdt_bidi_page_position *out)
{
    uint32_t i;
    if(!p || !out) return AMDT_INVALID_ARGUMENT;
    for(i=0;i<p->count;i++) {
        uint32_t scope=end?p->count-1-i:i,n=entry_stops(&p->entries[scope]);
        if(n) return position_at(p,scope,end?n-1:0,end?-1:1,out);
    }
    return AMDT_INVALID_ARGUMENT;
}
amdt_status amdt_cairo_bidi_page_step(const amdt_cairo_bidi_page *p,amdt_bidi_page_position from,
                                     int step,amdt_bidi_page_position *out)
{
    uint32_t i,n;
    amdt_caret dummy;
    if(!out || (step!=1 && step!=-1) ||
       amdt_cairo_bidi_page_semantic(p,from,&dummy)!=AMDT_OK) return AMDT_INVALID_ARGUMENT;
    n=entry_stops(&p->entries[from.scope]);
    if(step>0 && from.position.stop+1<n)
        return position_at(p,from.scope,from.position.stop+1,step,out);
    if(step<0 && from.position.stop)
        return position_at(p,from.scope,from.position.stop-1,step,out);
    if(step>0) {
        for(i=from.scope+1;i<p->count;i++)
            if(entry_stops(&p->entries[i])) return position_at(p,i,0,step,out);
    } else {
        for(i=from.scope;i>0;i--) {
            n=entry_stops(&p->entries[i-1]);
            if(n) return position_at(p,i-1,n-1,step,out);
        }
    }
    return AMDT_INVALID_ARGUMENT;
}
/* The retained stop arrays are in physical line order, then nondecreasing
 * X within a line (including duplicate X at directional/hidden edges).
 * Binary-search each candidate entry; no glyph scan, allocation or shaping. */
static amdt_status stop_point(const entry *e,uint32_t i,uint32_t *x,uint32_t *y)
{
    amdt_bidi_visual_stop stop;
    uint32_t h;
    amdt_status s=entry_stop(e,i,&stop,y,&h);
    if(s!=AMDT_OK) return s;
    *x=e->box.x*64u+stop.x; *y+=e->box.y*64u;
    return AMDT_OK;
}
amdt_status amdt_cairo_bidi_page_caret_point(const amdt_cairo_bidi_page *p,amdt_bidi_page_position pos,
                                            uint32_t *x,uint32_t *y)
{
    amdt_caret dummy;
    if(!x || !y || amdt_cairo_bidi_page_semantic(p,pos,&dummy)!=AMDT_OK) return AMDT_INVALID_ARGUMENT;
    return stop_point(&p->entries[pos.scope],pos.position.stop,x,y);
}
/* Lower or upper bound on one coordinate in an ordered interval. */
static amdt_status point_bound(const entry *e,uint32_t lo,uint32_t hi,uint32_t target,
                                int axis_y,int upper,uint32_t *out)
{
    while(lo<hi) {
        uint32_t mid=lo+(hi-lo)/2,x,y,v;
        amdt_status s=stop_point(e,mid,&x,&y);
        if(s!=AMDT_OK) return s;
        v=axis_y?y:x;
        if(v<target || (upper && v==target)) lo=mid+1; else hi=mid;
    }
    *out=lo; return AMDT_OK;
}
static uint32_t abs_diff(uint32_t a,uint32_t b) { return a>b?a-b:b-a; }
static uint32_t cell_distance(const amdt_bidi_page_box *b,uint32_t x)
{
    uint32_t lo=b->cell_x*64u,hi=(b->cell_x+b->cell_width)*64u;
    return x<lo?lo-x:x>=hi?x-hi+1:0;
}
amdt_status amdt_cairo_bidi_page_vertical(const amdt_cairo_bidi_page *p,amdt_bidi_page_position from,
                                         int direction,uint32_t preferred_x,amdt_bidi_page_position *out)
{
    uint32_t i,from_x,from_y,best_scope=AMDT_NONE,best_stop=0,best_dy=UINT32_MAX,best_dx=UINT32_MAX,best_x=0;
    amdt_status s;
    if(!out || (direction!=1 && direction!=-1) || preferred_x>PAGE_LIMIT*64u) return AMDT_INVALID_ARGUMENT;
    s=amdt_cairo_bidi_page_caret_point(p,from,&from_x,&from_y);
    if(s!=AMDT_OK) return s;
    for(i=0;i<p->count;) {
        uint32_t scope=i++,n,bound,lo,hi,x,y,dx,dy,candidate;
        const entry *e=&p->entries[scope];
        if(e->box.cell_width) {
            /* A table row occupies contiguous entries with the same Y.
             * Pick the nearest nonempty cell using half-open cell bounds,
             * before looking for its next line. No lateral jump due only
             * to another column having more wrapped lines in this row. */
            uint32_t row=e->box.cell_y,dist=entry_stops(e)?cell_distance(&e->box,preferred_x):UINT32_MAX;
            while(i<p->count && p->entries[i].box.cell_width && p->entries[i].box.cell_y==row) {
                const entry *q=&p->entries[i];
                uint32_t d=entry_stops(q)?cell_distance(&q->box,preferred_x):UINT32_MAX;
                if(d<dist) { dist=d; scope=i; }
                i++;
            }
            e=&p->entries[scope];
        }
        n=entry_stops(e); if(!n) continue;
        s=point_bound(e,0,n,from_y,1,direction>0,&bound); if(s!=AMDT_OK) return s;
        if(direction>0) { if(bound==n) continue; candidate=bound; }
        else { if(!bound) continue; candidate=bound-1; }
        s=stop_point(e,candidate,&x,&y); if(s!=AMDT_OK) return s;
        dy=abs_diff(y,from_y);
        if(!dy || dy>best_dy) continue;
        s=point_bound(e,0,n,y,1,0,&lo); if(s!=AMDT_OK) return s;
        s=point_bound(e,lo,n,y,1,1,&hi); if(s!=AMDT_OK) return s;
        s=point_bound(e,lo,hi,preferred_x,0,0,&bound); if(s!=AMDT_OK) return s;
        candidate=bound==hi?hi-1:bound;
        s=stop_point(e,candidate,&x,&y); if(s!=AMDT_OK) return s;
        if(bound>lo && bound<hi) {
            uint32_t lx,ly;
            s=stop_point(e,bound-1,&lx,&ly); if(s!=AMDT_OK) return s;
            if(abs_diff(lx,preferred_x)<abs_diff(x,preferred_x)) { x=lx; candidate=bound-1; }
        }
        /* Canonical first stop at the chosen X, including zero-advance
         * clusters and collapsed separators with multiple logical edges. */
        s=point_bound(e,lo,candidate+1,x,0,0,&candidate); if(s!=AMDT_OK) return s;
        dx=abs_diff(x,preferred_x);
        if(dy<best_dy || (dy==best_dy && (dx<best_dx || (dx==best_dx && x>best_x)))) {
            best_scope=scope; best_stop=candidate; best_dy=dy; best_dx=dx; best_x=x;
        }
    }
    if(best_scope==AMDT_NONE) return AMDT_INVALID_ARGUMENT;
    /* Prefer the existing affinity when the target accepts both. */
    return position_at(p,best_scope,best_stop,from.position.affinity==AMDT_DISPLAY_AFTER?1:-1,out);
}
amdt_status amdt_cairo_bidi_page_caret_rect(const amdt_cairo_bidi_page *p,amdt_bidi_page_position pos,
                                           amdt_bidi_page_caret_rect *out)
{
    const entry *e;
    amdt_bidi_visual_stop stop;
    amdt_caret dummy;
    uint32_t y,h;
    amdt_status s;
    if(!out || amdt_cairo_bidi_page_semantic(p,pos,&dummy)!=AMDT_OK) return AMDT_INVALID_ARGUMENT;
    e=&p->entries[pos.scope];
    s=entry_stop(e,pos.position.stop,&stop,&y,&h); if(s!=AMDT_OK) return s;
    *out=(amdt_bidi_page_caret_rect){e->box.x+stop.x/64,e->box.y+y/64,
        1+(stop.x%64!=0),ceil_px(y+h)-y/64};
    return AMDT_OK;
}
amdt_status amdt_cairo_bidi_page_select_all(const amdt_cairo_bidi_page *p,amdt_selection *out)
{
    uint32_t i;
    amdt_caret first={AMDT_NONE,0},last={AMDT_NONE,0};
    if(!p || !out) return AMDT_INVALID_ARGUMENT;
    for(i=0;i<p->count;i++) {
        const entry *e=&p->entries[i];
        amdt_caret a,b;
        amdt_status s;
        if(e->literal) {
            uint32_t leaf=amdt_get_node(p->doc,e->box.block)->first_child;
            const amdt_node *n=amdt_get_node(p->doc,leaf);
            if(!n || !n->text.length) continue;
            a=(amdt_caret){leaf,0}; b=(amdt_caret){leaf,n->text.length};
        } else {
            uint32_t len=(uint32_t)amdt_display_text(e->display).length;
            if(!len) continue;
            s=amdt_display_to_semantic(e->display,0,AMDT_DISPLAY_AFTER,&a);
            if(s!=AMDT_OK) return s;
            s=amdt_display_to_semantic(e->display,len,AMDT_DISPLAY_BEFORE,&b);
            if(s!=AMDT_OK) return s;
        }
        if(first.node==AMDT_NONE) first=a;
        last=b;
    }
    if(first.node==AMDT_NONE) return AMDT_INVALID_ARGUMENT;
    return amdt_selection_init(p->doc,first,last,out);
}
static int contains(int64_t x,int64_t y,uint32_t left,uint32_t top,uint32_t width,uint32_t height)
{
    return x>=left && y>=top && x<(int64_t)left+width && y<(int64_t)top+height;
}
static uint64_t distance(int64_t x,uint32_t left,uint32_t width)
{
    int64_t right=(int64_t)left+width;
    return x<left?(uint64_t)(left-x):x>=right?(uint64_t)(x-right+1):0;
}
amdt_status amdt_cairo_bidi_page_caret_at(const amdt_cairo_bidi_page *p,int32_t x,int32_t y,
                                          uint32_t sx,uint32_t sy,amdt_bidi_page_position *out)
{
    uint32_t i,best=AMDT_NONE;
    int64_t px=(int64_t)x+sx,py=(int64_t)y+sy;
    uint64_t closest_y=UINT64_MAX,closest_x=UINT64_MAX;
    amdt_bidi_visual_position position;
    amdt_status s;
    if(!p || !out) return AMDT_INVALID_ARGUMENT;
    /* Vertical flow first: horizontal overflow (e.g. a long code line)
     * must not capture hits on a later, narrower paragraph. Within the
     * same row use horizontal distance; table cells include padding.
     * Empty cells have no semantic caret. */
    for(i=0;i<p->count;i++) {
        const amdt_bidi_page_box *b=&p->entries[i].box;
        uint64_t dx,dy;
        if(!entry_stops(&p->entries[i])) continue;
        if(b->cell_width) {
            dx=distance(px,b->cell_x,b->cell_width); dy=distance(py,b->cell_y,b->cell_height);
        } else {
            dx=distance(px,b->x,b->width); dy=distance(py,b->y,b->height);
        }
        if(dy<closest_y || (dy==closest_y && dx<closest_x)) {
            closest_y=dy; closest_x=dx; best=i;
        }
    }
    if(best==AMDT_NONE) return AMDT_INVALID_ARGUMENT;
    if(p->entries[best].literal) s=amdt_bidi_literal_hit(p->entries[best].literal,
        (px-p->entries[best].box.x)*64,(py-p->entries[best].box.y)*64,&position);
    else s=amdt_bidi_geometry_caret_at(p->entries[best].box.geometry,
        (px-p->entries[best].box.x)*64,(py-p->entries[best].box.y)*64,&position);
    if(s==AMDT_OK) *out=(amdt_bidi_page_position){best,position};
    return s;
}
amdt_action amdt_cairo_bidi_page_action_at(const amdt_cairo_bidi_page *p,uint32_t width,uint32_t height,
                                          int32_t x,int32_t y,uint32_t sx,uint32_t sy)
{
    amdt_action none={p?p->doc:NULL,AMDT_NONE,AMDT_ACTION_NONE};
    uint32_t i;
    int64_t px=(int64_t)x+sx,py=(int64_t)y+sy;
    if(!p || !width || !height || width>VIEW_LIMIT || height>VIEW_LIMIT ||
       sx>PAGE_LIMIT || sy>PAGE_LIMIT || x<0 || y<0 || (uint32_t)x>=width || (uint32_t)y>=height) return none;
    for(i=0;i<p->count;i++) {
        const amdt_bidi_page_box *b=&p->entries[i].box;
        uint32_t link;
        if(!contains(px,py,b->x,b->y,b->width,b->height)) continue;
        if(b->literal) return amdt_action_at(b->literal,(uint32_t)((px-b->x)*64),(uint32_t)((py-b->y)*64));
        link=amdt_bidi_geometry_link_at(b->geometry,(px-b->x)*64,(py-b->y)*64);
        if(link!=AMDT_NONE) return amdt_action_for_node(p->doc,link);
    }
    return none;
}
int amdt_cairo_bidi_page_anchor_scroll(const amdt_cairo_bidi_page *p,const amdt_navigation *nav,uint32_t *out)
{
    uint32_t i;
    if(!p || !nav || !out || nav->document!=p->doc || nav->kind!=AMDT_NAV_ANCHOR) return 0;
    if(nav->anchor==0) { *out=0; return 1; }
    for(i=0;i<p->count;i++) {
        if(p->entries[i].box.block==nav->anchor && amdt_get_node(p->doc,nav->anchor)->kind==AMDT_HEADING) {
            *out=p->entries[i].box.y; return 1;
        }
    }
    return 0;
}
/* Intersect a cross-scope semantic range with the displayed logical
 * interval. Collapse-gap affinities expand a selected portion of a
 * collapsed whitespace to its one visible box. */
static amdt_status project_range(const amdt_bidi_page_box *b,const amdt_selection *r,
                                 amdt_bidi_display_range *out)
{
    amdt_caret start,end;
    uint32_t n=(uint32_t)amdt_display_text(b->display).length;
    amdt_status s;
    *out=(amdt_bidi_display_range){0,0};
    if(!n || !before(r->start,r->end)) return AMDT_OK;
    s=amdt_display_to_semantic(b->display,0,AMDT_DISPLAY_AFTER,&start); if(s!=AMDT_OK) return s;
    s=amdt_display_to_semantic(b->display,n,AMDT_DISPLAY_BEFORE,&end); if(s!=AMDT_OK) return s;
    if(!before(r->start,end) || !before(start,r->end)) return AMDT_OK;
    out->end=n;
    if(before(start,r->start)) {
        s=amdt_display_from_semantic(b->display,r->start,AMDT_DISPLAY_BEFORE,&out->start);
        if(s!=AMDT_OK) return s;
    }
    if(before(r->end,end)) {
        s=amdt_display_from_semantic(b->display,r->end,AMDT_DISPLAY_AFTER,&out->end);
        if(s!=AMDT_OK) return s;
    }
    return AMDT_OK;
}
amdt_status amdt_cairo_bidi_page_render_ex(const amdt_cairo_bidi_page *p,uint32_t width,uint32_t height,
                                           uint32_t sx,uint32_t sy,const amdt_bidi_page_render_options *render,
                                           amdt_cairo_bitmap **out)
{
    amdt_cairo_bitmap *b=NULL;
    cairo_t *cr=NULL;
    amdt_status s,finish;
    uint32_t i;
    amdt_caret dummy;
    const amdt_selection *selection=render?render->selection:NULL;
    const amdt_bidi_page_position *caret=render?render->caret:NULL;
    if(!out) return AMDT_INVALID_ARGUMENT;
    *out=NULL;
    if(!p || (selection && !amdt_selection_valid(p->doc,selection)) ||
       (caret && amdt_cairo_bidi_page_semantic(p,*caret,&dummy)!=AMDT_OK)) return AMDT_INVALID_ARGUMENT;
    if(sx>PAGE_LIMIT || sy>PAGE_LIMIT) return AMDT_LIMIT;
    s=amdt_bidi_canvas_create(width,height,&b,&cr); if(s!=AMDT_OK) return s;
    cairo_translate(cr,-(double)sx,-(double)sy);
    /* Paint structural backgrounds before content and markers. */
    for(i=0;i<p->count;i++) {
        const amdt_bidi_page_box *box=&p->entries[i].box;
        if(!box->cell_width) continue;
        if(amdt_get_node(p->doc,box->block)->kind==AMDT_TABLE_HEADER)
            cairo_set_source_rgb(cr,0.90,0.93,0.96);
        else cairo_set_source_rgb(cr,0.98,0.98,0.99);
        cairo_rectangle(cr,box->cell_x,box->cell_y,box->cell_width,box->cell_height);
        cairo_fill(cr);
        cairo_set_source_rgb(cr,0.77,0.81,0.86);
        cairo_rectangle(cr,box->cell_x+0.5,box->cell_y+0.5,box->cell_width-1,box->cell_height-1);
        cairo_set_line_width(cr,1); cairo_stroke(cr);
    }
    for(i=0;i<p->decor_count;i++) {
        const decor *d=&p->decorations[i];
        if(d->kind==DEC_MARKER) {
            uint32_t label_w,label_h;
            s=amdt_bidi_label(p->fonts.regular,d->marker,cr,d->x+d->width,d->y,&label_w,&label_h);
            if(s!=AMDT_OK) goto done;
        } else {
            cairo_set_source_rgb(cr,0.64,0.69,0.76);
            cairo_rectangle(cr,d->x,d->y,d->width,d->height); cairo_fill(cr);
        }
    }
    /* Deliberately full reference traversal; no guessed ink culling.
     * Cell clipping keeps font overhangs from painting another cell. */
    for(i=0;i<p->count;i++) {
        const entry *e=&p->entries[i];
        const amdt_bidi_page_box *box=&e->box;
        amdt_cairo_bidi_scope_render_options options={0};
        amdt_bidi_display_range range;
        if(e->literal) {
            amdt_cairo_render_options literal_options={selection,render?render->syntax_highlight:1};
            s=amdt_bidi_literal_paint(e->literal,cr,box->x,box->y,&literal_options,
                                     caret && caret->scope==i?&caret->position:NULL);
            if(s!=AMDT_OK) goto done;
            continue;
        }
        if(selection) {
            s=project_range(box,selection,&range); if(s!=AMDT_OK) goto done;
            if(range.start<range.end) options.selection=&range;
        }
        if(caret && caret->scope==i) options.caret=&caret->position;
        cairo_save(cr);
        if(box->cell_width) {
            cairo_rectangle(cr,box->cell_x+1,box->cell_y+1,box->cell_width-2,box->cell_height-2);
            cairo_clip(cr);
        }
        s=amdt_bidi_scope_paint(e->scope,cr,box->x,box->y,&options);
        cairo_restore(cr);
        if(s!=AMDT_OK) goto done;
    }
done:
    finish=amdt_bidi_canvas_finish(cr); if(s==AMDT_OK) s=finish;
    if(s==AMDT_OK) *out=b; else amdt_cairo_bitmap_free(b);
    return s;
}


amdt_status amdt_cairo_bidi_page_render(const amdt_cairo_bidi_page *p,uint32_t width,uint32_t height,
                                        uint32_t sx,uint32_t sy,const amdt_selection *selection,
                                        const amdt_bidi_page_position *caret,amdt_cairo_bitmap **out)
{
    amdt_bidi_page_render_options options={selection,caret,1};
    return amdt_cairo_bidi_page_render_ex(p,width,height,sx,sy,&options,out);
}
