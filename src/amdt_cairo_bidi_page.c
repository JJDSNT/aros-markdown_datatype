#include "amdt_cairo_bidi_page.h"
#include "amdt_cairo_bidi_internal.h"
#include "amdt_grow.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#define VIEW_LIMIT 4096u
#define DEPTH_LIMIT 128u
#define GAP 7u     /* between blocks; lines of a block have none */
#define INDENT 28u
#define CELL_PAD 6u
#define FOCUS 2    /* outline of the target with the keyboard focus */
#define PAGE_LIMIT AMDT_BIDI_PAGE_EXTENT_LIMIT

typedef struct {
    amdt_bidi_page_box box;
    /* Remade on demand (ensure): all NULL while not in the cache. */
    amdt_display *display;
    amdt_cairo_bidi_scope *scope;
    amdt_bidi_literal *literal;
    uint32_t newer,older,weight;       /* cache list, most recent first */
    uint32_t fit,missing,content;      /* content: widest line, pixels */
    uint32_t natural,least;            /* table cells: content on one line, and at one unit per line */
    int soft;                          /* some line ends only for lack of width */
    int image;                         /* that can be reduced to the width */
    amdt_alignment alignment;
    amdt_caret start,end;              /* start.node AMDT_NONE: no text */
} entry;
typedef enum { DEC_RULE,DEC_QUOTE,DEC_MARKER } decor_kind;
typedef struct {
    decor_kind kind;
    uint32_t x,y,width,height;
    char marker[24];
} decor;
/* Measures of words, handed on from a page to the next width. */
typedef struct { uint32_t users; amdt_bidi_words *words; } shared_words;
struct amdt_cairo_bidi_page {
    const amdt_document *doc;
    amdt_cairo_fonts fonts;
    entry *entries;
    decor *decorations;
    uint32_t count,capacity,decor_count,decor_capacity,width,height,right;
    amdt_bidi_page_stats stats;
    amdt_bidi_page_options opt;
    uint32_t newest,oldest,cached,allowance,reach;
    shared_words *words; /* NULL without memory for it: only slower */
};
static uint32_t min(uint32_t a,uint32_t b) { return a<b?a:b; }
static uint32_t max(uint32_t a,uint32_t b) { return a>b?a:b; }
static uint32_t ceil_px(uint32_t x) { return (uint32_t)(((uint64_t)x+63u)/64u); }
static uint32_t available(const amdt_cairo_bidi_page *p,uint32_t x)
{ return p->right>x?p->right-x:1; }
typedef struct { double left,top,right,bottom; } view; /* document pixels */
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
    memset(o,0,sizeof(*o));
    o->max_scopes=o->max_lines=o->max_glyphs=o->max_probes=o->max_probe_bytes=AMDT_UNLIMITED;
    o->max_literal_bytes=o->max_literal_fragments=AMDT_UNLIMITED;
    o->cache_glyphs=AMDT_BIDI_PAGE_CACHE_GLYPHS;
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
    if(p->words && !--p->words->users) { amdt_bidi_words_free(p->words->words); free(p->words); }
    free(p->entries); free(p->decorations); free(p);
}
uint32_t amdt_cairo_bidi_page_width(const amdt_cairo_bidi_page *p) { return p?p->width:0; }
uint32_t amdt_cairo_bidi_page_height(const amdt_cairo_bidi_page *p) { return p?p->height:0; }
uint32_t amdt_cairo_bidi_page_count(const amdt_cairo_bidi_page *p) { return p?p->count:0; }
amdt_bidi_page_stats amdt_cairo_bidi_page_statistics(const amdt_cairo_bidi_page *p)
{
    amdt_bidi_page_stats z={0};
    if(p) { z=p->stats; z.cached_glyphs=p->cached; }
    return z;
}
static void unlink_entry(amdt_cairo_bidi_page *p,uint32_t i)
{
    entry *e=&p->entries[i];
    if(!e->weight) return;
    if(e->newer==AMDT_NONE) p->newest=e->older; else p->entries[e->newer].older=e->older;
    if(e->older==AMDT_NONE) p->oldest=e->newer; else p->entries[e->older].newer=e->newer;
    p->cached-=e->weight; e->weight=0;
}
static void drop(amdt_cairo_bidi_page *p,uint32_t i)
{
    entry *e=&p->entries[i];
    unlink_entry(p,i);
    amdt_cairo_bidi_scope_free(e->scope); e->scope=NULL;
    amdt_bidi_literal_free(e->literal); e->literal=NULL;
    amdt_display_free(e->display); e->display=NULL;
    e->box.display=NULL; e->box.geometry=NULL; e->box.literal=NULL;
}
/* Make entry i the most recent one and let go of the oldest above the
 * allowance, but never of i itself. */
static void keep(amdt_cairo_bidi_page *p,uint32_t i,uint32_t weight)
{
    entry *e=&p->entries[i];
    unlink_entry(p,i);
    weight=weight<UINT32_MAX/4?weight+1:UINT32_MAX/4;
    while(p->oldest!=AMDT_NONE && (p->cached>p->allowance || weight>p->allowance-p->cached)) drop(p,p->oldest);
    e->weight=weight; e->newer=AMDT_NONE; e->older=p->newest;
    if(p->newest==AMDT_NONE) p->oldest=i; else p->entries[p->newest].newer=i;
    p->newest=i; p->cached+=weight;
}
static amdt_status reserve_entry(amdt_cairo_bidi_page *p,entry **out)
{
    amdt_status s=amdt_grow(&p->entries,&p->capacity,p->count,p->opt.max_scopes,sizeof(*p->entries));
    if(s!=AMDT_OK) return s;
    *out=&p->entries[p->count++]; memset(*out,0,sizeof(**out));
    (*out)->start.node=(*out)->end.node=AMDT_NONE; return AMDT_OK;
}
static amdt_status decoration(amdt_cairo_bidi_page *p,decor d)
{
    amdt_status s=amdt_grow(&p->decorations,&p->decor_capacity,p->decor_count,AMDT_UNLIMITED,sizeof(d));
    if(s!=AMDT_OK) return s;
    p->decorations[p->decor_count++]=d;
    return extent(p,d.x,d.width,d.y,d.height);
}
static amdt_status project(const amdt_cairo_bidi_page *p,entry *e,int cancel)
{
    amdt_display_options o;
    amdt_status s;
    if(e->display) return AMDT_OK;
    amdt_display_options_init(&o); o.pictures=p->opt.pictures;
    if(cancel) { o.cancel=p->opt.cancel; o.cancel_context=p->opt.cancel_context; }
    s=e->box.group==AMDT_NONE?amdt_display_build(p->doc,e->box.block,&o,&e->display):
                              amdt_display_build_group(p->doc,e->box.block,e->box.group,&o,&e->display);
    if(s==AMDT_OK) e->box.display=e->display;
    return s;
}
/* Fit the entry's text. Without budgets and cancellation the same input gives
 * the same lines, so a block dropped from the cache comes back identical. */
static amdt_status fit_lines(const amdt_cairo_bidi_page *p,entry *e,const amdt_bidi_wrap_options *o)
{
    amdt_bidi_shape_analysis *a=NULL;
    amdt_cairo_bidi_scope *scope=NULL;
    amdt_status s=project(p,e,o->cancel!=NULL);
    if(s==AMDT_OK) s=amdt_bidi_shape_analyze(e->display,AMDT_BIDI_AUTO_LTR,&a);
    if(s==AMDT_OK) s=amdt_bidi_scope_build_content(a,&p->fonts,e->fit,o,&scope);
    amdt_bidi_shape_analysis_free(a);
    if(s!=AMDT_OK) return s;
    amdt_cairo_bidi_scope_free(e->scope); e->scope=scope; e->box.geometry=NULL;
    return AMDT_OK;
}
static amdt_status fit_entry(amdt_cairo_bidi_page *p,uint32_t i,uint32_t fit,amdt_alignment alignment)
{
    entry *e=&p->entries[i];
    amdt_bidi_wrap_options o;
    amdt_bidi_wrap_stats work;
    amdt_cairo_bidi_scope_stats stats;
    amdt_status s;
    if(cancelled(p)) return AMDT_CANCELLED;
    if(!fit || fit>PAGE_LIMIT) return AMDT_LIMIT;
    amdt_bidi_wrap_options_init(&o);
    o.cancel=p->opt.cancel; o.cancel_context=p->opt.cancel_context; o.alignment=alignment; o.line_gap=0;
    o.words=p->words?p->words->words:NULL; o.measure=1; o.pictures=p->opt.pictures;
    o.max_lines=p->opt.max_lines-p->stats.lines;
    o.max_glyphs=p->opt.max_glyphs-p->stats.glyphs;
    o.max_probes=p->opt.max_probes-p->stats.probes;
    o.max_probe_bytes=p->opt.max_probe_bytes-p->stats.probe_bytes;
    if(!o.max_lines || !o.max_glyphs || !o.max_probes || !o.max_probe_bytes) return AMDT_LIMIT;
    e->fit=fit; e->alignment=alignment;
    s=fit_lines(p,e,&o);
    if(s!=AMDT_OK) return s;
    work=amdt_bidi_scope_work(e->scope); stats=amdt_cairo_bidi_scope_statistics(e->scope);
    p->stats.lines+=stats.lines; p->stats.glyphs+=work.glyphs;
    p->stats.probes+=work.probes; p->stats.probe_bytes+=work.probe_bytes;
    p->stats.missing+=work.missing-e->missing; e->missing=work.missing;
    p->reach=max(p->reach,amdt_bidi_scope_reach(e->scope));
    e->soft=amdt_bidi_scope_soft(e->scope);
    e->content=ceil_px(stats.content_width); e->box.width=max(fit,e->content);
    e->box.height=max(1,ceil_px(stats.content_height));
    if(amdt_bidi_scope_shaped(e->scope)) keep(p,i,work.glyphs); else drop(p,i);
    return AMDT_OK;
}
/* The entry with its glyphs, and its caret geometry when asked. The page is
 * logically constant: only the cache changes, and use is serialized. */
static amdt_status ensure(const amdt_cairo_bidi_page *page,uint32_t i,int geometry,const entry **out)
{
    amdt_cairo_bidi_page *p=(amdt_cairo_bidi_page *)page;
    entry *e=&p->entries[i];
    amdt_status s=AMDT_OK;
    *out=e;
    if(amdt_get_node(p->doc,e->box.block)->kind==AMDT_CODE_BLOCK ||
       amdt_get_node(p->doc,e->box.block)->kind==AMDT_HTML_BLOCK) {
        if(!e->literal) {
            s=amdt_bidi_literal_build(p->doc,e->box.block,&p->fonts,e->fit,AMDT_UNLIMITED,AMDT_UNLIMITED,
                                      AMDT_UNLIMITED,AMDT_UNLIMITED,NULL,NULL,&e->literal);
            if(s!=AMDT_OK) return s;
            e->box.literal=amdt_bidi_literal_layout(e->literal); p->stats.remade++;
        }
        keep(p,i,amdt_bidi_literal_work(e->literal).glyphs);
        return AMDT_OK;
    }
    if(!e->scope) {
        amdt_bidi_wrap_options o;
        amdt_bidi_wrap_options_init(&o); o.alignment=e->alignment; o.line_gap=0;
        o.words=p->words?p->words->words:NULL; o.pictures=p->opt.pictures;
        s=fit_lines(p,e,&o);
        if(s!=AMDT_OK) { drop(p,i); return s; }
        p->stats.remade++;
    }
    keep(p,i,amdt_bidi_scope_work(e->scope).glyphs);
    if(geometry) {
        s=amdt_bidi_scope_geometry(e->scope,e->display);
        e->box.geometry=amdt_cairo_bidi_scope_geometry(e->scope);
    }
    return s;
}
static int has_text(const entry *e) { return e->start.node!=AMDT_NONE; }
const amdt_bidi_page_box *amdt_cairo_bidi_page_box(const amdt_cairo_bidi_page *p,uint32_t i)
{
    const entry *e;
    return p && i<p->count && ensure(p,i,1,&e)==AMDT_OK?&e->box:NULL;
}
/* Entries come in document order, so the same index is the same block. */
static const entry *earlier(const amdt_cairo_bidi_page *p,uint32_t i)
{
    const amdt_cairo_bidi_page *old=p->opt.previous;
    const entry *e=&p->entries[i],*o;
    if(!old || i>=old->count) return NULL;
    o=&old->entries[i];
    if(o->image) return NULL;
    return o->box.block==e->box.block && o->box.group==e->box.group?o:NULL;
}
static void take(amdt_cairo_bidi_page *p,uint32_t i,const entry *o,uint32_t fit,amdt_alignment alignment)
{
    entry *e=&p->entries[i];
    e->start=o->start; e->end=o->end; e->missing=o->missing; e->soft=o->soft;
    e->content=o->content; e->natural=o->natural; e->least=o->least;
    e->box.height=o->box.height; e->box.width=max(fit,e->content);
    e->fit=fit; e->alignment=alignment;
    p->stats.missing+=e->missing; p->stats.reused++;
}
static amdt_status create_entry(amdt_cairo_bidi_page *p,uint32_t block,uint32_t group,
                                uint32_t fit,amdt_alignment alignment)
{
    amdt_status s;
    entry *e;
    uint32_t i;
    if(cancelled(p)) return AMDT_CANCELLED;
    s=reserve_entry(p,&e); if(s!=AMDT_OK) return s;
    e->box.block=block; e->box.group=group;
    {
        const entry *o=earlier(p,p->count-1);
        if(o && !o->soft && o->content<=fit && fit<=PAGE_LIMIT) {
            take(p,p->count-1,o,fit,alignment); p->stats.scopes++; return AMDT_OK;
        }
    }
    s=project(p,e,1); if(s!=AMDT_OK) return s;
    for(i=0;p->opt.pictures && i<amdt_display_run_count(e->display);i++)
        e->image|=amdt_display_get_run(e->display,i)->flags&AMDT_DISPLAY_PICTURE;
    if(amdt_display_text(e->display).length) {
        s=amdt_display_to_semantic(e->display,0,AMDT_DISPLAY_AFTER,&e->start);
        if(s==AMDT_OK) s=amdt_display_to_semantic(e->display,(uint32_t)amdt_display_text(e->display).length,
                                                  AMDT_DISPLAY_BEFORE,&e->end);
        if(s!=AMDT_OK) return s;
    }
    s=fit_entry(p,p->count-1,fit,alignment);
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
/* Of the text and the copy button: the header line spans the width asked for. */
static uint32_t literal_width(const amdt_layout *l)
{
    uint32_t i,width=0;
    for(i=0;i<amdt_layout_line_count(l);i++) {
        const amdt_line *line=amdt_layout_line(l,i);
        width=max(width,line->x+(line->flags&AMDT_LINE_CODE_HEADER?line->action_width:line->width));
    }
    return ceil_px(width);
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
    {
        /* Lines of code do not wrap: at another width only the band changes. */
        const entry *o=earlier(p,p->count-1);
        if(o) {
            take(p,p->count-1,o,e->fit,AMDT_ALIGN_DEFAULT);
            p->stats.scopes++; p->stats.literal_blocks++;
            s=extent(p,x,e->box.width,*y,e->box.height+GAP);
            if(s==AMDT_OK) *y+=e->box.height+GAP;
            return s;
        }
    }
    s=amdt_bidi_literal_build(p->doc,block,&p->fonts,e->fit,
        p->opt.max_literal_bytes-p->stats.literal_bytes,
        p->opt.max_lines-p->stats.lines,
        p->opt.max_literal_fragments-p->stats.literal_fragments,
        p->opt.max_glyphs-p->stats.glyphs,p->opt.cancel,p->opt.cancel_context,&e->literal);
    if(s!=AMDT_OK) return s;
    work=amdt_bidi_literal_work(e->literal);
    if(work.bytes) {
        e->start=(amdt_caret){amdt_get_node(p->doc,block)->first_child,0};
        e->end=(amdt_caret){e->start.node,work.bytes};
    }
    e->box.literal=amdt_bidi_literal_layout(e->literal);
    e->content=literal_width(e->box.literal); e->box.width=max(e->fit,e->content);
    e->box.height=max(1,ceil_px(amdt_layout_height(e->box.literal)));
    p->stats.lines+=work.lines; p->stats.glyphs+=work.glyphs;
    p->stats.literal_bytes+=work.bytes; p->stats.literal_fragments+=work.fragments;
    p->stats.literal_rtl_fragments+=work.rtl_fragments;
    p->stats.literal_escaped_fragments+=work.escaped_fragments;
    e->missing=work.escaped_fragments; p->stats.missing+=e->missing;
    p->stats.scopes++; p->stats.literal_blocks++;
    s=extent(p,x,e->box.width,*y,e->box.height+GAP);
    if(s==AMDT_OK) *y+=e->box.height+GAP;
    keep(p,p->count-1,work.glyphs);
    return s;
}
typedef struct { uint32_t least,natural,width; } column; /* content, then with padding */
/* As wide as the content asks, down to what is available; below the widest
 * indivisible unit of a column the table overflows instead of cutting text. */
static amdt_status column_widths(amdt_cairo_bidi_page *p,column *col,uint32_t cols,uint32_t begin,uint32_t room,
                                 uint32_t *total)
{
    uint64_t natural=0,least=0,spare,flex,left;
    uint32_t c,i;
    for(c=0;c<cols;c++) natural+=(col[c].natural=max(1,col[c].natural)+2*CELL_PAD);
    if(natural<=room) {
        for(c=0;c<cols;c++) col[c].width=col[c].natural;
        *total=(uint32_t)natural; return AMDT_OK;
    }
    /* Only a table that has to shrink needs the indivisible widths. */
    for(i=begin;i<p->count;i++) {
        entry *e=&p->entries[i];
        if(!e->least) {
            const entry *o=earlier(p,i);
            if(o && o->least) e->least=o->least;
            else {
                /* Measured aside: the one-line fit of the cell may still stand. */
                uint32_t content=e->content,height=e->box.height,width=e->box.width,fit=e->fit;
                int soft=e->soft;
                amdt_status s=fit_entry(p,i,1,AMDT_ALIGN_LEFT);
                if(s!=AMDT_OK) return s;
                e->least=max(1,e->content); drop(p,i);
                e->content=content; e->box.height=height; e->box.width=width; e->fit=fit; e->soft=soft;
            }
        }
        c=(i-begin)%cols; col[c].least=max(col[c].least,e->least);
    }
    for(c=0;c<cols;c++) least+=(col[c].least=min(max(1,col[c].least)+2*CELL_PAD,col[c].natural));
    if(least>PAGE_LIMIT) return AMDT_LIMIT;
    left=spare=room>least?room-least:0; flex=natural-least;
    for(c=0;c<cols;c++) {
        uint64_t share=flex?spare*(col[c].natural-col[c].least)/flex:0;
        col[c].width=col[c].least+(uint32_t)share; left-=share;
    }
    for(c=0;c<cols && left;c++) if(col[c].width<col[c].natural) { col[c].width++; left--; }
    *total=(uint32_t)(least+spare-left); return AMDT_OK;
}
static amdt_status table_columns(amdt_cairo_bidi_page *p,uint32_t id,uint32_t x,uint32_t *y,column *col)
{
    const amdt_node *t=amdt_get_node(p->doc,id);
    uint32_t cols=t->table_columns,section,row,cell,c,begin=p->count,i,start,table_width=0;
    amdt_status s;
    for(section=t->first_child;section!=AMDT_NONE;section=amdt_get_node(p->doc,section)->next_sibling) {
        const amdt_node *sec=amdt_get_node(p->doc,section);
        if(sec->kind!=AMDT_TABLE_HEAD && sec->kind!=AMDT_TABLE_BODY) return AMDT_RENDER_ERROR;
        for(row=sec->first_child;row!=AMDT_NONE;row=amdt_get_node(p->doc,row)->next_sibling) {
            const amdt_node *r=amdt_get_node(p->doc,row);
            if(r->kind!=AMDT_TABLE_ROW) return AMDT_RENDER_ERROR;
            c=0;
            for(cell=r->first_child;cell!=AMDT_NONE;cell=amdt_get_node(p->doc,cell)->next_sibling) {
                const amdt_node *n=amdt_get_node(p->doc,cell);
                entry *e;
                if(c>=cols || (n->kind!=AMDT_TABLE_HEADER && n->kind!=AMDT_TABLE_CELL)) return AMDT_RENDER_ERROR;
                s=create_entry(p,cell,AMDT_NONE,PAGE_LIMIT,AMDT_ALIGN_LEFT);
                if(s!=AMDT_OK) return s;
                e=&p->entries[p->count-1]; e->natural=e->content;
                col[c].natural=max(col[c].natural,e->natural);
                c++;
            }
            if(c!=cols) return AMDT_RENDER_ERROR;
        }
    }
    s=column_widths(p,col,cols,begin,available(p,x),&table_width);
    if(s!=AMDT_OK) return s;
    for(i=begin;i<p->count;i++) {
        entry *e=&p->entries[i];
        uint32_t fit=col[(i-begin)%cols].width-2*CELL_PAD;
        amdt_alignment alignment=amdt_get_node(p->doc,e->box.block)->alignment;
        if(e->content>fit) {
            s=fit_entry(p,i,fit,alignment);
            if(s!=AMDT_OK) return s;
        } else if(e->fit!=fit) {
            /* The same lines in a narrower box: only their origins change. */
            drop(p,i); e->fit=fit; e->alignment=alignment;
        }
        if(e->content>fit) return AMDT_LIMIT;
        e->box.width=fit;
    }
    for(start=begin;start<p->count;start+=cols) {
        uint32_t h=20,xx=x;
        for(c=0;c<cols;c++) h=max(h,p->entries[start+c].box.height+2*CELL_PAD);
        s=extent(p,x,table_width,*y,h); if(s!=AMDT_OK) return s;
        for(c=0;c<cols;c++) {
            amdt_bidi_page_box *b=&p->entries[start+c].box;
            b->cell_x=xx; b->cell_y=*y; b->cell_width=col[c].width; b->cell_height=h;
            b->x=xx+CELL_PAD; b->y=*y+CELL_PAD; xx+=col[c].width;
        }
        *y+=h;
    }
    s=extent(p,x,table_width,*y,GAP); if(s==AMDT_OK) *y+=GAP;
    return s;
}
static amdt_status table(amdt_cairo_bidi_page *p,uint32_t id,uint32_t x,uint32_t *y)
{
    uint32_t cols=amdt_get_node(p->doc,id)->table_columns;
    column *col;
    amdt_status s;
    if(!cols) return AMDT_LIMIT;
    col=calloc(cols,sizeof(*col));
    if(!col) return AMDT_OUT_OF_MEMORY;
    s=table_columns(p,id,x,y,col);
    free(col); return s;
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
        xx=x+max(INDENT,marker_w+8);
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
        s=children(p,id,x+INDENT,y,depth); if(s!=AMDT_OK) return s;
        d.kind=DEC_QUOTE; d.x=x+INDENT/2; d.y=start; d.width=2; d.height=*y>start+GAP?*y-start-GAP:1;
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
       !p->opt.max_literal_bytes || !p->opt.max_literal_fragments) { amdt_cairo_bidi_page_free(p); return AMDT_INVALID_ARGUMENT; }
    p->newest=p->oldest=AMDT_NONE; p->allowance=p->opt.cache_glyphs; p->reach=amdt_bidi_fonts_reach(fonts);
    if(p->opt.previous && (p->opt.previous->doc!=doc || memcmp(&p->opt.previous->fonts,fonts,sizeof(*fonts)))) p->opt.previous=NULL;
    if(p->opt.previous) p->reach=max(p->reach,p->opt.previous->reach);
    if(p->opt.previous && p->opt.previous->words) { p->words=p->opt.previous->words; p->words->users++; }
    else if((p->words=calloc(1,sizeof(*p->words)))!=NULL) {
        uint32_t i,bytes=0;
        for(i=0;i<amdt_node_count(doc) && bytes<(1u<<20);i++) bytes+=(uint32_t)amdt_string(doc,amdt_get_node(doc,i)->text).length;
        p->words->users=1; p->words->words=amdt_bidi_words_create(bytes);
    }
    if(p->opt.previous && p->opt.previous->opt.pictures!=p->opt.pictures) p->opt.previous=NULL;
    p->doc=doc; p->fonts=*fonts; inset=min(12,width/4); y=inset; p->right=width-inset; p->width=p->right;
    s=cancelled(p)?AMDT_CANCELLED:children(p,0,inset,&y,0);
    if(s==AMDT_OK) {
        if(p->width>PAGE_LIMIT-inset || max(y,p->height)>PAGE_LIMIT-inset) s=AMDT_LIMIT;
        else { p->width=max(width,p->width+inset); p->height=max(y,p->height)+inset; }
    }
    p->opt.previous=NULL;
    if(s==AMDT_OK) *out=p; else amdt_cairo_bidi_page_free(p);
    return s;
}

amdt_status amdt_cairo_bidi_page_semantic(const amdt_cairo_bidi_page *p,amdt_bidi_page_position pos,amdt_caret *out)
{
    const entry *e;
    amdt_status s;
    if(!p || pos.scope>=p->count) return AMDT_INVALID_ARGUMENT;
    s=ensure(p,pos.scope,1,&e); if(s!=AMDT_OK) return s;
    if(e->literal) return amdt_bidi_literal_semantic(e->literal,pos.position,out);
    return amdt_bidi_geometry_semantic(e->box.geometry,pos.position,out);
}
amdt_status amdt_cairo_bidi_page_selection(const amdt_cairo_bidi_page *p,amdt_bidi_page_position a,
                                           amdt_bidi_page_position b,amdt_selection *out)
{
    amdt_caret first,last;
    amdt_status s;
    if(!p || !out || a.scope>=p->count || b.scope>=p->count) return AMDT_INVALID_ARGUMENT;
    if(a.scope==b.scope) {
        const entry *e;
        s=ensure(p,a.scope,1,&e); if(s!=AMDT_OK) return s;
        if(!e->literal) return amdt_bidi_geometry_selection(e->box.geometry,a.position,b.position,out);
    }
    s=amdt_cairo_bidi_page_semantic(p,a,&first); if(s!=AMDT_OK) return s;
    s=amdt_cairo_bidi_page_semantic(p,b,&last); if(s!=AMDT_OK) return s;
    return amdt_selection_init(p->doc,first,last,out);
}
amdt_status amdt_cairo_bidi_page_find(const amdt_cairo_bidi_page *p,uint32_t block,uint32_t group,
                                      uint32_t offset,amdt_display_affinity affinity,amdt_bidi_page_position *out)
{
    const entry *e;
    amdt_status s;
    uint32_t i,stop;
    if(!p || !out) return AMDT_INVALID_ARGUMENT;
    for(i=0;i<p->count;i++) {
        const amdt_bidi_page_box *b=&p->entries[i].box;
        if(b->block!=block || b->group!=group) continue;
        s=ensure(p,i,1,&e); if(s!=AMDT_OK) return s;
        stop=amdt_bidi_geometry_find(e->box.geometry,offset,affinity,0);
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
        amdt_status s;
        if(!has_text(e) || before(caret,e->start) || before(e->end,caret)) continue;
        s=ensure(p,i,1,&e); if(s!=AMDT_OK) return s;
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
/* For an entry from ensure() with geometry. */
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
    const entry *e;
    amdt_status s=ensure(p,scope,1,&e);
    if(s==AMDT_OK) s=entry_stop(e,index,&stop,&y,&h);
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
        uint32_t scope=end?p->count-1-i:i;
        const entry *e=&p->entries[scope];
        amdt_status s;
        if(!has_text(e)) continue;
        s=ensure(p,scope,1,&e); if(s!=AMDT_OK) return s;
        return position_at(p,scope,end?entry_stops(e)-1:0,end?-1:1,out);
    }
    return AMDT_INVALID_ARGUMENT;
}
amdt_status amdt_cairo_bidi_page_step(const amdt_cairo_bidi_page *p,amdt_bidi_page_position from,
                                     int step,amdt_bidi_page_position *out)
{
    uint32_t i,n;
    const entry *e;
    amdt_status s;
    amdt_caret dummy;
    if(!out || (step!=1 && step!=-1) ||
       amdt_cairo_bidi_page_semantic(p,from,&dummy)!=AMDT_OK) return AMDT_INVALID_ARGUMENT;
    s=ensure(p,from.scope,1,&e); if(s!=AMDT_OK) return s;
    n=entry_stops(e);
    if(step>0 && from.position.stop+1<n)
        return position_at(p,from.scope,from.position.stop+1,step,out);
    if(step<0 && from.position.stop)
        return position_at(p,from.scope,from.position.stop-1,step,out);
    if(step>0) {
        for(i=from.scope+1;i<p->count;i++)
            if(has_text(&p->entries[i])) return position_at(p,i,0,step,out);
    } else {
        for(i=from.scope;i>0;i--) {
            if(!has_text(&p->entries[i-1])) continue;
            s=ensure(p,i-1,1,&e); if(s!=AMDT_OK) return s;
            return position_at(p,i-1,entry_stops(e)-1,step,out);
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
    return stop_point(&p->entries[pos.scope],pos.position.stop,x,y); /* just ensured */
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
    /* Away from the caret, so that the first line found bounds the rest and
     * distant blocks are never remade. */
    for(i=0;i<p->count;) {
        uint32_t scope,first,last,n,bound,lo,hi,x,y,dx,dy,candidate;
        const entry *e;
        first=last=direction>0?i:p->count-1-i;
        e=&p->entries[first];
        if(e->box.cell_width) {
            /* A table row occupies contiguous entries with the same Y. */
            uint32_t row=e->box.cell_y;
            while(first && p->entries[first-1].box.cell_width && p->entries[first-1].box.cell_y==row) first--;
            while(last+1<p->count && p->entries[last+1].box.cell_width && p->entries[last+1].box.cell_y==row) last++;
        }
        i+=last-first+1;
        scope=first;
        if(e->box.cell_width) {
            /* Pick the nearest nonempty cell using half-open cell bounds,
             * before looking for its next line. No lateral jump due only
             * to another column having more wrapped lines in this row. */
            uint32_t dist=UINT32_MAX,c;
            for(c=first;c<=last;c++) {
                const entry *q=&p->entries[c];
                uint32_t d=has_text(q)?cell_distance(&q->box,preferred_x):UINT32_MAX;
                if(d<dist) { dist=d; scope=c; }
            }
        }
        e=&p->entries[scope];
        if(!has_text(e)) continue;
        if(direction>0) {
            if((e->box.y+e->box.height)*64u<=from_y) continue;
            if(best_scope!=AMDT_NONE && e->box.y*64u>from_y && e->box.y*64u-from_y>best_dy) continue;
        } else {
            uint32_t bottom=(e->box.y+e->box.height)*64u;
            if(e->box.y*64u>=from_y) continue;
            if(best_scope!=AMDT_NONE && bottom<from_y && from_y-bottom>best_dy) continue;
        }
        s=ensure(p,scope,1,&e); if(s!=AMDT_OK) return s;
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
        if(!has_text(e)) continue;
        if(first.node==AMDT_NONE) first=e->start;
        last=e->end;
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
    const entry *e;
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
        if(!has_text(&p->entries[i])) continue;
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
    s=ensure(p,best,1,&e); if(s!=AMDT_OK) return s;
    if(e->literal) s=amdt_bidi_literal_hit(e->literal,(px-e->box.x)*64,(py-e->box.y)*64,&position);
    else s=amdt_bidi_geometry_caret_at(e->box.geometry,(px-e->box.x)*64,(py-e->box.y)*64,&position);
    if(s==AMDT_OK) *out=(amdt_bidi_page_position){best,position};
    return s;
}
amdt_action amdt_cairo_bidi_page_action_at(const amdt_cairo_bidi_page *p,uint32_t width,uint32_t height,
                                          int32_t x,int32_t y,uint32_t sx,uint32_t sy)
{
    amdt_action none={p?p->doc:NULL,AMDT_NONE,AMDT_ACTION_NONE};
    const entry *e;
    uint32_t i;
    int64_t px=(int64_t)x+sx,py=(int64_t)y+sy;
    if(!p || !width || !height || width>VIEW_LIMIT || height>VIEW_LIMIT ||
       sx>PAGE_LIMIT || sy>PAGE_LIMIT || x<0 || y<0 || (uint32_t)x>=width || (uint32_t)y>=height) return none;
    for(i=0;i<p->count;i++) {
        const amdt_bidi_page_box *b=&p->entries[i].box;
        uint32_t link;
        if(!contains(px,py,b->x,b->y,b->width,b->height)) continue;
        if(ensure(p,i,1,&e)!=AMDT_OK) return none;
        if(b->literal) return amdt_action_at(b->literal,(uint32_t)((px-b->x)*64),(uint32_t)((py-b->y)*64));
        link=amdt_bidi_geometry_link_at(b->geometry,(px-b->x)*64,(py-b->y)*64);
        if(link!=AMDT_NONE) return amdt_action_for_node(p->doc,link);
    }
    return none;
}
/* The first node after `id` and all that is in it; nodes are in document order. */
static uint32_t node_after(const amdt_document *doc,uint32_t id)
{
    while(id!=AMDT_NONE) {
        const amdt_node *n=amdt_get_node(doc,id);
        if(n->next_sibling!=AMDT_NONE) return n->next_sibling;
        id=n->parent;
    }
    return (uint32_t)amdt_node_count(doc);
}
static int holds(const entry *e,uint32_t node,uint32_t after)
{ return has_text(e) && e->start.node<after && e->end.node>=node; }
/* The pieces of a target in one entry. */
static amdt_status target_boxes(const amdt_cairo_bidi_page *p,uint32_t i,uint32_t node,
                                amdt_bidi_page_caret_rect *out,uint32_t capacity,uint32_t *count)
{
    const amdt_bidi_page_box *b=&p->entries[i].box;
    const entry *e;
    uint32_t k,n,right=0,last=AMDT_NONE;
    amdt_status s=ensure(p,i,1,&e);
    if(s!=AMDT_OK) return s;
    if(e->literal) {
        const amdt_line *l=amdt_layout_line(b->literal,0);
        if(b->block!=node || !l || !(l->flags&AMDT_LINE_CODE_HEADER) || !l->action_width) return AMDT_OK;
        if(*count<capacity)
            out[*count]=(amdt_bidi_page_caret_rect){b->x+(l->x+l->width-l->action_width)/64u,b->y+l->y/64u,
                                                    ceil_px(l->action_width),ceil_px(l->ascent+l->descent)};
        ++*count; return AMDT_OK;
    }
    n=amdt_bidi_geometry_cluster_count(b->geometry);
    for(k=0;k<n;k++) {
        const amdt_bidi_visual_cluster *c=amdt_bidi_geometry_cluster(b->geometry,k);
        const amdt_bidi_visual_line *l;
        amdt_bidi_page_caret_rect r;
        if(c->link!=node || !c->width) continue;
        l=amdt_bidi_geometry_line(b->geometry,c->line);
        r.x=b->x+c->x/64u; r.y=b->y+l->y/64u;
        r.width=b->x+ceil_px(c->x+c->width)-r.x; r.height=b->y+ceil_px(l->y+l->height)-r.y;
        if(last==c->line && right==c->x) {
            if(*count<=capacity) out[*count-1].width=r.x+r.width-out[*count-1].x;
        } else {
            if(*count<capacity) out[*count]=r;
            ++*count;
        }
        last=c->line; right=c->x+c->width;
    }
    return AMDT_OK;
}
amdt_status amdt_cairo_bidi_page_target(const amdt_cairo_bidi_page *p,uint32_t node,
                                        amdt_bidi_page_caret_rect *out,uint32_t capacity,uint32_t *count)
{
    uint32_t i,after;
    amdt_status s;
    if(!p || !count || (capacity && !out)) return AMDT_INVALID_ARGUMENT;
    *count=0;
    if(amdt_action_for_node(p->doc,node).kind==AMDT_ACTION_NONE) return AMDT_OK;
    after=node_after(p->doc,node);
    for(i=0;i<p->count;i++) {
        if(!holds(&p->entries[i],node,after)) continue;
        s=target_boxes(p,i,node,out,capacity,count); if(s!=AMDT_OK) return s;
    }
    return AMDT_OK;
}
amdt_status amdt_cairo_bidi_page_next_target(const amdt_cairo_bidi_page *p,uint32_t from,int direction,
                                             uint32_t top,uint32_t bottom,uint32_t *out)
{
    uint32_t nodes,k,i,id;
    int limited=!from;
    if(!p || !out || (direction!=1 && direction!=-1) || from>=amdt_node_count(p->doc)) return AMDT_INVALID_ARGUMENT;
    nodes=(uint32_t)amdt_node_count(p->doc);
    id=from?from:direction>0?0:nodes;
    i=direction>0?0:p->count;
    /* Nodes and entries are both in document order: one pass over each, and a
     * second one for what the limits or the start left out. Only entries that
     * can hold the answer are looked into. */
    for(k=0;k<2*nodes;k++) {
        uint32_t after,j,n=0;
        int seen=0;
        if(direction>0) { if(++id>=nodes) { id=1; i=0; limited=0; } }
        else if(id<=1) { id=nodes-1; i=p->count; limited=0; }
        else --id;
        if(id>=nodes) break; /* only the document itself */
        if(amdt_action_for_node(p->doc,id).kind==AMDT_ACTION_NONE) continue;
        after=node_after(p->doc,id);
        if(direction>0) while(i<p->count && (!has_text(&p->entries[i]) || p->entries[i].end.node<id)) i++;
        else while(i && (!has_text(&p->entries[i-1]) || p->entries[i-1].start.node>=after)) i--;
        for(j=direction>0?i:i-1;j<p->count;j+=(uint32_t)direction) {
            const entry *e=&p->entries[j];
            amdt_bidi_page_caret_rect r[16];
            uint32_t q;
            amdt_status s;
            if(!has_text(e)) continue;
            if(!holds(e,id,after)) break;
            if(limited && (direction>0?e->box.y+e->box.height<=top:e->box.y>=bottom)) continue;
            n=0;
            s=target_boxes(p,j,id,r,16,&n); if(s!=AMDT_OK) return s;
            for(q=0;q<n && q<16;q++) seen|=!limited || (direction>0?r[q].y+r[q].height>top:r[q].y<bottom);
            if(seen) { *out=id; return AMDT_OK; }
        }
    }
    return AMDT_INVALID_ARGUMENT;
}
int amdt_cairo_bidi_page_anchor_scroll(const amdt_cairo_bidi_page *p,const amdt_navigation *nav,uint32_t *out)
{
    uint32_t i;
    if(!p || !nav || !out || nav->document!=p->doc || nav->kind!=AMDT_NAV_ANCHOR) return 0;
    if(nav->anchor==0) { *out=0; return 1; }
    for(i=0;i<p->count;i++) {
        uint32_t block=p->entries[i].box.block;
        if(block==nav->anchor || amdt_get_node(p->doc,block)->parent==nav->anchor) { /* a cell of the row */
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
/* Rectangles may be as long as the document; Cairo's device space is not. */
static void fill(cairo_t *cr,const view *v,double x,double y,double w,double h)
{
    double right=x+w,bottom=y+h;
    if(x<v->left) x=v->left;
    if(y<v->top) y=v->top;
    if(right>v->right) right=v->right;
    if(bottom>v->bottom) bottom=v->bottom;
    if(x<right && y<bottom) { cairo_rectangle(cr,x,y,right-x,bottom-y); cairo_fill(cr); }
}
static int visible(const view *v,uint32_t x,uint32_t y,uint32_t w,uint32_t h,uint32_t reach)
{
    return x<v->right+reach && (double)x+w+reach>v->left && y<v->bottom+reach && (double)y+h+reach>v->top;
}
amdt_status amdt_cairo_bidi_page_render_ex(const amdt_cairo_bidi_page *p,uint32_t width,uint32_t height,
                                           uint32_t sx,uint32_t sy,const amdt_bidi_page_render_options *render,
                                           amdt_cairo_bitmap **out)
{
    amdt_cairo_bitmap *b=NULL;
    cairo_t *cr=NULL;
    amdt_status s,finish;
    uint32_t i,shown=0;
    view v={sx,sy,(double)sx+width,(double)sy+height};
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
        double x=box->cell_x,y=box->cell_y,w=box->cell_width,h=box->cell_height;
        if(!box->cell_width || !visible(&v,box->cell_x,box->cell_y,box->cell_width,box->cell_height,1)) continue;
        if(amdt_get_node(p->doc,box->block)->kind==AMDT_TABLE_HEADER)
            cairo_set_source_rgb(cr,0.90,0.93,0.96);
        else cairo_set_source_rgb(cr,0.98,0.98,0.99);
        fill(cr,&v,x,y,w,h);
        cairo_set_source_rgb(cr,0.77,0.81,0.86);
        fill(cr,&v,x,y,w,1); fill(cr,&v,x,y+h-1,w,1);
        fill(cr,&v,x,y+1,1,h-2); fill(cr,&v,x+w-1,y+1,1,h-2);
    }
    for(i=0;i<p->decor_count;i++) {
        const decor *d=&p->decorations[i];
        if(d->kind==DEC_MARKER) {
            uint32_t label_w,label_h;
            if(!visible(&v,d->x,d->y,d->width,d->height,p->reach)) continue;
            s=amdt_bidi_label(p->fonts.regular,d->marker,cr,d->x+d->width,d->y,&label_w,&label_h);
            if(s!=AMDT_OK) goto done;
        } else {
            cairo_set_source_rgb(cr,0.64,0.69,0.76);
            fill(cr,&v,d->x,d->y,d->width,d->height);
        }
    }
    /* Skip only what cannot reach the view with any glyph of its fonts.
     * Cell clipping keeps font overhangs from painting another cell. */
    for(i=0;i<p->count;i++) {
        const entry *e=&p->entries[i];
        const amdt_bidi_page_box *box=&e->box;
        amdt_cairo_bidi_scope_render_options options={0};
        amdt_bidi_display_range range;
        int selected=selection && has_text(e) && before(selection->start,e->end) && before(e->start,selection->end);
        int here=caret && caret->scope==i;
        if(!visible(&v,box->x,box->y,box->width,box->height,p->reach)) continue;
        s=ensure(p,i,selected || here,&e); if(s!=AMDT_OK) goto done;
        shown=e->weight<UINT32_MAX/2-shown?shown+e->weight:UINT32_MAX/2;
        if(e->literal) {
            amdt_cairo_render_options literal_options={selection,render?render->syntax_highlight:1};
            s=amdt_bidi_literal_paint(e->literal,cr,box->x,box->y,v.top,v.bottom,&literal_options,
                                     here?&caret->position:NULL);
            if(s!=AMDT_OK) goto done;
            continue;
        }
        if(selected) {
            s=project_range(box,selection,&range); if(s!=AMDT_OK) goto done;
            if(range.start<range.end) options.selection=&range;
        }
        if(here) options.caret=&caret->position;
        cairo_save(cr);
        if(box->cell_width) {
            cairo_rectangle(cr,box->cell_x+1,box->cell_y+1,box->cell_width-2,box->cell_height-2);
            cairo_clip(cr);
        }
        s=amdt_bidi_scope_paint(e->scope,cr,box->x,box->y,v.top,v.bottom,&options);
        cairo_restore(cr);
        if(s!=AMDT_OK) goto done;
    }
    if(render && render->focus && amdt_action_for_node(p->doc,render->focus).kind!=AMDT_ACTION_NONE) {
        uint32_t after=node_after(p->doc,render->focus);
        for(i=0;i<p->count;i++) {
            const amdt_bidi_page_box *box=&p->entries[i].box;
            amdt_bidi_page_caret_rect r[64];
            uint32_t k,n=0;
            if(!holds(&p->entries[i],render->focus,after) ||
               !visible(&v,box->x,box->y,box->width,box->height,p->reach)) continue;
            s=target_boxes(p,i,render->focus,r,64,&n); if(s!=AMDT_OK) goto done;
            cairo_set_source_rgb(cr,0.05,0.35,0.75);
            for(k=0;k<n && k<64;k++) {
                double x=(double)r[k].x-FOCUS,y=(double)r[k].y-FOCUS+1,w=r[k].width+2.0*FOCUS,h=r[k].height+2.0*FOCUS-2;
                fill(cr,&v,x,y,w,FOCUS); fill(cr,&v,x,y+h-FOCUS,w,FOCUS);
                fill(cr,&v,x,y,FOCUS,h); fill(cr,&v,x+w-FOCUS,y,FOCUS,h);
            }
        }
    }
done:
    if(shown>p->opt.cache_glyphs/2) ((amdt_cairo_bidi_page *)p)->allowance=max(p->opt.cache_glyphs,shown*2);
    else ((amdt_cairo_bidi_page *)p)->allowance=p->opt.cache_glyphs;
    finish=amdt_bidi_canvas_finish(cr); if(s==AMDT_OK) s=finish;
    if(s==AMDT_OK) *out=b; else amdt_cairo_bitmap_free(b);
    return s;
}


amdt_status amdt_cairo_bidi_page_render(const amdt_cairo_bidi_page *p,uint32_t width,uint32_t height,
                                        uint32_t sx,uint32_t sy,const amdt_selection *selection,
                                        const amdt_bidi_page_position *caret,amdt_cairo_bitmap **out)
{
    amdt_bidi_page_render_options options={selection,caret,1,0};
    return amdt_cairo_bidi_page_render_ex(p,width,height,sx,sy,&options,out);
}
