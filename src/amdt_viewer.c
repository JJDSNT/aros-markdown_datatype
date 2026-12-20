#include "amdt_viewer.h"
#ifdef AMDT_WITH_BIDI_SHAPING
#include "amdt_viewer_bidi.h"
#endif

#include <stdlib.h>
#include <string.h>

#define VIEW_LIMIT 4096u
#define SCROLL_LIMIT (0x3fffffffu/64u)

typedef struct {
    uint32_t x,y,anchor; /* AMDT_NONE = pixel location; 0 = document start */
} location;

struct amdt_viewer {
    const amdt_document *doc;
    amdt_cairo_fonts fonts;
    amdt_cairo_page *page;
#ifdef AMDT_WITH_BIDI_SHAPING
    amdt_cairo_bidi_page *bidi;
    amdt_bidi_page_options bidi_options;
    amdt_bidi_page_position bidi_caret,bidi_anchor;
    int has_bidi_caret,has_bidi_anchor;
    uint32_t preferred_x;
    int has_preferred_x;
    uint32_t focus; /* 0 = none */
#endif
    uint32_t width,height,max_x,max_y;
    location history[AMDT_VIEWER_HISTORY_LIMIT];
    unsigned count,index;
    amdt_selection selection;
    int has_selection;
    struct {
        int active,dragged,has_caret;
        int32_t x,y;
        amdt_action action;
        amdt_caret caret;
#ifdef AMDT_WITH_BIDI_SHAPING
        amdt_bidi_page_position bidi_position;
#endif
    } press;
};

static uint32_t min_u(uint32_t a,uint32_t b) { return a<b?a:b; }
static uint32_t scroll_max(uint32_t natural,uint32_t visible)
{ return natural>visible?min_u(natural-visible,SCROLL_LIMIT):0; }

static location *current(amdt_viewer *v) { return &v->history[v->index]; }
static const location *current_const(const amdt_viewer *v) { return &v->history[v->index]; }

static void limits(amdt_viewer *v)
{
#ifdef AMDT_WITH_BIDI_SHAPING
    if(v->bidi) {
        v->max_x=scroll_max(amdt_cairo_bidi_page_width(v->bidi),v->width);
        v->max_y=scroll_max(amdt_cairo_bidi_page_height(v->bidi),v->height);
        return;
    }
#endif
    v->max_x=scroll_max(amdt_cairo_page_width(v->page),v->width);
    v->max_y=scroll_max(amdt_cairo_page_height(v->page),v->height);
}

static int anchor_scroll(const amdt_viewer *v,const amdt_navigation *nav,uint32_t *y)
{
#ifdef AMDT_WITH_BIDI_SHAPING
    if(v->bidi) return amdt_cairo_bidi_page_anchor_scroll(v->bidi,nav,y);
#endif
    return amdt_cairo_anchor_scroll(v->page,nav,y);
}

static void restore(amdt_viewer *v)
{
    location *p=current(v);
    if(p->anchor!=AMDT_NONE) {
        amdt_navigation nav={AMDT_NAV_ANCHOR,v->doc,{NULL,0},p->anchor};
        uint32_t y;
        if(anchor_scroll(v,&nav,&y)) p->y=y;
        else p->anchor=AMDT_NONE;
    }
    p->x=min_u(p->x,v->max_x); p->y=min_u(p->y,v->max_y);
}

static amdt_status size_status(uint32_t w,uint32_t h)
{
    if(!w || !h) return AMDT_INVALID_ARGUMENT;
    return w>VIEW_LIMIT || h>VIEW_LIMIT?AMDT_LIMIT:AMDT_OK;
}

amdt_status amdt_viewer_create(const amdt_document *doc,const amdt_cairo_fonts *fonts,
                               uint32_t width,uint32_t height,amdt_viewer **out)
{
    amdt_viewer *v;
    amdt_status status;
    if(!out) return AMDT_INVALID_ARGUMENT;
    *out=NULL;
    if(!doc || !fonts) return AMDT_INVALID_ARGUMENT;
    status=size_status(width,height);
    if(status!=AMDT_OK) return status;
    v=calloc(1,sizeof(*v));
    if(!v) return AMDT_OUT_OF_MEMORY;
    status=amdt_cairo_page_build(doc,fonts,width,&v->page);
    if(status!=AMDT_OK) { free(v); return status; }
    (void)amdt_cairo_page_prepare_viewport(v->page);
    v->doc=doc; v->fonts=*fonts; v->width=width; v->height=height; v->count=1;
    v->history[0].anchor=0;
    limits(v); *out=v; return AMDT_OK;
}

#ifdef AMDT_WITH_BIDI_SHAPING
amdt_status amdt_viewer_create_bidi(const amdt_document *doc,const amdt_cairo_fonts *fonts,
                                    uint32_t width,uint32_t height,const amdt_bidi_page_options *options,
                                    amdt_viewer **out)
{
    amdt_viewer *v;
    amdt_status s;
    if(!out) return AMDT_INVALID_ARGUMENT;
    *out=NULL;
    if(!doc || !fonts) return AMDT_INVALID_ARGUMENT;
    s=size_status(width,height); if(s!=AMDT_OK) return s;
    v=calloc(1,sizeof(*v)); if(!v) return AMDT_OUT_OF_MEMORY;
    amdt_bidi_page_options_init(&v->bidi_options);
    if(options) v->bidi_options=*options;
    s=amdt_cairo_bidi_page_build(doc,fonts,width,&v->bidi_options,&v->bidi);
    if(s!=AMDT_OK) { free(v); return s; }
    v->doc=doc; v->fonts=*fonts; v->width=width; v->height=height;
    v->count=1; v->history[0].anchor=0; limits(v); *out=v; return AMDT_OK;
}
const amdt_cairo_bidi_page *amdt_viewer_bidi_page(const amdt_viewer *v)
{ return v?v->bidi:NULL; }
#endif
void amdt_viewer_free(amdt_viewer *v)
{
    if(v) {
#ifdef AMDT_WITH_BIDI_SHAPING
        amdt_cairo_bidi_page_free(v->bidi);
#endif
        amdt_cairo_page_free(v->page); free(v);
    }
}

amdt_status amdt_viewer_state_get(const amdt_viewer *v,amdt_viewer_state *out)
{
    const location *p;
    if(!out) return AMDT_INVALID_ARGUMENT;
    memset(out,0,sizeof(*out));
    if(!v) return AMDT_INVALID_ARGUMENT;
    p=current_const(v);
    out->width=v->width; out->height=v->height;
    out->scroll_x=p->x; out->scroll_y=p->y;
    out->max_x=v->max_x; out->max_y=v->max_y;
    out->can_back=v->index>0; out->can_forward=v->index+1<v->count;
    return AMDT_OK;
}

const amdt_cairo_page *amdt_viewer_page(const amdt_viewer *v)
{ return v?v->page:NULL; }

void amdt_viewer_cancel(amdt_viewer *v)
{ if(v) memset(&v->press,0,sizeof(v->press)); }

#ifdef AMDT_WITH_BIDI_SHAPING
static int remap_position(const amdt_cairo_bidi_page *old,const amdt_cairo_bidi_page *next,
                           amdt_bidi_page_position pos,amdt_bidi_page_position *out)
{
    amdt_caret caret;
    if(amdt_cairo_bidi_page_semantic(old,pos,&caret)!=AMDT_OK) return 0;
    return amdt_cairo_bidi_page_find_semantic(next,caret,pos.position.affinity,out)==AMDT_OK;
}
static amdt_status resize_bidi(amdt_viewer *v,uint32_t width)
{
    amdt_cairo_bidi_page *next=NULL;
    amdt_bidi_page_position caret,anchor;
    int has_caret,has_anchor;
    amdt_bidi_page_options options=v->bidi_options;
    amdt_status s;
    options.previous=v->bidi;
    s=amdt_cairo_bidi_page_build(v->doc,&v->fonts,width,&options,&next);
    if(s!=AMDT_OK) return s; /* No state changed until next is complete. */
    has_caret=v->has_bidi_caret && remap_position(v->bidi,next,v->bidi_caret,&caret);
    has_anchor=v->has_bidi_anchor && remap_position(v->bidi,next,v->bidi_anchor,&anchor);
    amdt_cairo_bidi_page_free(v->bidi); v->bidi=next;
    v->has_bidi_caret=has_caret; v->has_bidi_anchor=has_anchor && has_caret;
    v->has_preferred_x=0;
    if(has_caret) v->bidi_caret=caret;
    if(v->has_bidi_anchor) v->bidi_anchor=anchor;
    return AMDT_OK;
}
#endif
amdt_status amdt_viewer_resize(amdt_viewer *v,uint32_t width,uint32_t height)
{
    amdt_status status=size_status(width,height);
    amdt_cairo_page *page=NULL;
    if(!v) return AMDT_INVALID_ARGUMENT;
    if(status!=AMDT_OK) return status;
    if(width==v->width && height==v->height) return AMDT_OK;
    if(width!=v->width) {
#ifdef AMDT_WITH_BIDI_SHAPING
        if(v->bidi) {
            status=resize_bidi(v,width);
            if(status!=AMDT_OK) return status;
        } else
#endif
        {
            status=amdt_cairo_page_build(v->doc,&v->fonts,width,&page);
            if(status!=AMDT_OK) return status;
            (void)amdt_cairo_page_prepare_viewport(page);
            amdt_cairo_page_free(v->page); v->page=page;
        }
    }
    amdt_viewer_cancel(v);
    v->width=width; v->height=height;
    limits(v); restore(v); return AMDT_OK;
}

amdt_status amdt_viewer_scroll(amdt_viewer *v,uint32_t x,uint32_t y)
{
    location *p;
    if(!v) return AMDT_INVALID_ARGUMENT;
    p=current(v); x=min_u(x,v->max_x); y=min_u(y,v->max_y);
    if(x!=p->x || y!=p->y) amdt_viewer_cancel(v);
    if(y!=p->y) p->anchor=AMDT_NONE;
    p->x=x; p->y=y; return AMDT_OK;
}

int amdt_viewer_back(amdt_viewer *v)
{
    if(!v || !v->index) return 0;
    amdt_viewer_cancel(v); --v->index; restore(v); return 1;
}
int amdt_viewer_forward(amdt_viewer *v)
{
    if(!v || v->index+1>=v->count) return 0;
    amdt_viewer_cancel(v); ++v->index; restore(v); return 1;
}

static int inside(const amdt_viewer *v,int32_t x,int32_t y)
{ return x>=0 && y>=0 && (uint32_t)x<v->width && (uint32_t)y<v->height; }

static amdt_status hit(amdt_viewer *v,int32_t x,int32_t y,amdt_action *a)
{
    const location *p=current_const(v);
#ifdef AMDT_WITH_BIDI_SHAPING
    if(v->bidi) {
        *a=amdt_cairo_bidi_page_action_at(v->bidi,v->width,v->height,x,y,p->x,p->y);
        return AMDT_OK;
    }
#endif
    return amdt_cairo_action_at(v->page,v->width,v->height,x,y,p->x,p->y,a);
}

amdt_status amdt_viewer_down(amdt_viewer *v,int32_t x,int32_t y)
{
    const location *p;
    amdt_action a;
    amdt_caret caret={AMDT_NONE,0};
    int has_caret=0;
    amdt_status status;
    if(!v) return AMDT_INVALID_ARGUMENT;
    amdt_viewer_cancel(v);
#ifdef AMDT_WITH_BIDI_SHAPING
    v->focus=0;
#endif
    if(!inside(v,x,y)) return AMDT_OK;
    status=hit(v,x,y,&a);
    if(status!=AMDT_OK) return status;
    p=current_const(v);
    if(a.kind!=AMDT_ACTION_COPY_CODE) {
#ifdef AMDT_WITH_BIDI_SHAPING
        if(v->bidi) {
            status=amdt_cairo_bidi_page_caret_at(v->bidi,x,y,p->x,p->y,&v->press.bidi_position);
            has_caret=status==AMDT_OK;
        } else
#endif
        {
            status=amdt_cairo_caret_at(v->page,x,y,p->x,p->y,&caret);
            has_caret=caret.node!=AMDT_NONE;
        }
        if(status!=AMDT_OK && status!=AMDT_INVALID_ARGUMENT) return status;
    }
    v->press.active=1; v->press.x=x; v->press.y=y; v->press.action=a;
    v->press.caret=caret; v->press.has_caret=has_caret;
#ifdef AMDT_WITH_BIDI_SHAPING
    v->has_preferred_x=0;
#endif
    return AMDT_OK;
}

static uint64_t delta(int32_t a,int32_t b)
{
    int64_t d=(int64_t)a-b;
    return (uint64_t)(d<0?-d:d);
}

/* Bounded tick acceleration, safe even for INT32_MIN/MAX input.
 * Positive overshoot is one-based at the first pixel outside. */
static uint32_t drag_axis(uint32_t pos,uint32_t limit,uint32_t visible,int32_t pointer)
{
    int64_t over=pointer<0?-(int64_t)pointer:(int64_t)pointer-visible+1;
    uint32_t amount;
    if(over<=0) return pos;
    amount=(uint32_t)(1+(over-1)/4);
    amount=min_u(amount,AMDT_VIEWER_DRAG_SCROLL_MAX);
    if(pointer<0) return pos-min_u(pos,amount);
    return pos+min_u(limit-pos,amount);
}
static amdt_status move_drag(amdt_viewer *v,int32_t x,int32_t y,int scroll_tick)
{
    location *p;
    uint32_t sx,sy;
    amdt_caret caret;
    amdt_selection range;
    amdt_status status;
    if(!v) return AMDT_INVALID_ARGUMENT;
    if(!v->press.active || (scroll_tick && inside(v,x,y))) return AMDT_OK;
    if(delta(x,v->press.x)>=AMDT_VIEWER_DRAG_THRESHOLD ||
       delta(y,v->press.y)>=AMDT_VIEWER_DRAG_THRESHOLD) v->press.dragged=1;
    if(!v->press.dragged || !v->press.has_caret) return AMDT_OK;
    p=current(v); sx=p->x; sy=p->y;
    if(scroll_tick) {
        sx=drag_axis(sx,v->max_x,v->width,x);
        sy=drag_axis(sy,v->max_y,v->height,y);
    }
    /* Choose the endpoint at the edge of the prospective viewport. */
    if(x<0) x=0; else if((uint32_t)x>=v->width) x=(int32_t)v->width-1;
    if(y<0) y=0; else if((uint32_t)y>=v->height) y=(int32_t)v->height-1;
#ifdef AMDT_WITH_BIDI_SHAPING
    if(v->bidi) {
        amdt_bidi_page_position to;
        status=amdt_cairo_bidi_page_caret_at(v->bidi,x,y,sx,sy,&to);
        if(status==AMDT_OK)
            status=amdt_cairo_bidi_page_selection(v->bidi,v->press.bidi_position,to,&range);
        if(status!=AMDT_OK) { amdt_viewer_cancel(v); return status; }
        v->bidi_caret=to; v->bidi_anchor=v->press.bidi_position;
        v->has_bidi_caret=v->has_bidi_anchor=1;
        v->has_preferred_x=0;
    } else
#endif
    {
        status=amdt_cairo_caret_at(v->page,x,y,sx,sy,&caret);
        if(status!=AMDT_OK) { amdt_viewer_cancel(v); return status; }
        status=amdt_selection_init(v->doc,v->press.caret,caret,&range);
        if(status!=AMDT_OK) { amdt_viewer_cancel(v); return status; }
    }
    /* Commit scroll and selection together. Do not call manual scroll:
     * it deliberately cancels the gesture. */
    if(sy!=p->y) p->anchor=AMDT_NONE;
    p->x=sx; p->y=sy;
    v->selection=range;
    v->has_selection=range.start.node!=range.end.node || range.start.offset!=range.end.offset;
    return AMDT_OK;
}
amdt_status amdt_viewer_move(amdt_viewer *v,int32_t x,int32_t y)
{ return move_drag(v,x,y,0); }
amdt_status amdt_viewer_drag_scroll(amdt_viewer *v,int32_t x,int32_t y)
{ return move_drag(v,x,y,1); }

static void event_init(amdt_viewer_event *out)
{
    memset(out,0,sizeof(*out));
    out->action=amdt_action_for_node(NULL,AMDT_NONE); out->navigation.anchor=AMDT_NONE;
}

static amdt_status activate(amdt_viewer *v,amdt_action a,amdt_viewer_event *out)
{
    amdt_navigation nav;
    amdt_status status;
    uint32_t y;
    if(a.kind==AMDT_ACTION_NONE) return AMDT_OK;
    if(a.kind==AMDT_ACTION_COPY_CODE) { out->action=a; return AMDT_OK; }
    status=amdt_action_navigation(v->doc,a,&nav);
    if(status!=AMDT_OK) return status;
    if(nav.kind==AMDT_NAV_ANCHOR) {
        location *p=current(v);
        if(!anchor_scroll(v,&nav,&y)) return AMDT_RENDER_ERROR;
        y=min_u(y,v->max_y);
        if(p->anchor!=nav.anchor || p->x!=0 || p->y!=y) {
            /* Preserve the current location, truncate forward branch, evict
             * oldest when full. Distinct anchors may clamp to the same Y. */
            if(v->index+1==AMDT_VIEWER_HISTORY_LIMIT) {
                memmove(v->history,v->history+1,(AMDT_VIEWER_HISTORY_LIMIT-1)*sizeof(location));
                --v->index;
            }
            ++v->index; v->count=v->index+1;
            *current(v)=(location){0,y,nav.anchor};
        }
    }
    out->action=a; out->navigation=nav; return AMDT_OK;
}

amdt_status amdt_viewer_up(amdt_viewer *v,int32_t x,int32_t y,amdt_viewer_event *out)
{
    amdt_action released,a;
    amdt_status status;
    if(!out) { amdt_viewer_cancel(v); return AMDT_INVALID_ARGUMENT; }
    event_init(out);
    if(!v) return AMDT_INVALID_ARGUMENT;
    if(!v->press.active) return AMDT_OK;
    status=amdt_viewer_move(v,x,y);
    if(status!=AMDT_OK || !v->press.active) { amdt_viewer_cancel(v); return status; }
    status=hit(v,x,y,&released);
    if(status!=AMDT_OK) { amdt_viewer_cancel(v); return status; }
    a=amdt_action_click(v->press.action,released,v->press.dragged);
    if(!v->press.dragged && v->press.action.kind==AMDT_ACTION_NONE &&
       released.kind==AMDT_ACTION_NONE && inside(v,x,y)) {
        v->has_selection=0;
#ifdef AMDT_WITH_BIDI_SHAPING
        if(v->bidi) {
            const location *p=current_const(v);
            v->has_bidi_caret=amdt_cairo_bidi_page_caret_at(v->bidi,x,y,p->x,p->y,&v->bidi_caret)==AMDT_OK;
            v->has_bidi_anchor=v->has_bidi_caret;
            if(v->has_bidi_caret) v->bidi_anchor=v->bidi_caret;
        }
#endif
    }
    amdt_viewer_cancel(v);
    return activate(v,a,out);
}

amdt_status amdt_viewer_activate(amdt_viewer *v,uint32_t node,amdt_viewer_event *out)
{
    amdt_action a;
    if(!out) return AMDT_INVALID_ARGUMENT;
    event_init(out);
    if(!v) return AMDT_INVALID_ARGUMENT;
    a=amdt_action_for_node(v->doc,node);
    if(a.kind==AMDT_ACTION_NONE) return AMDT_INVALID_ARGUMENT;
    amdt_viewer_cancel(v); return activate(v,a,out);
}

const amdt_selection *amdt_viewer_selection(const amdt_viewer *v)
{ return v && v->has_selection?&v->selection:NULL; }

amdt_status amdt_viewer_selection_set(amdt_viewer *v,const amdt_selection *range)
{
    if(!v || (range && !amdt_selection_valid(v->doc,range))) return AMDT_INVALID_ARGUMENT;
    amdt_viewer_cancel(v);
    v->has_selection=range!=NULL;
    if(range) v->selection=*range;
#ifdef AMDT_WITH_BIDI_SHAPING
    v->has_bidi_caret=v->has_bidi_anchor=0; /* caller range has no visual affinity */
    v->has_preferred_x=0;
#endif
    return AMDT_OK;
}

amdt_status amdt_viewer_copy_selection(const amdt_viewer *v,char *buffer,size_t capacity,size_t *length)
{
    if(!v || !v->has_selection) { if(length) *length=0; return AMDT_INVALID_ARGUMENT; }
    return amdt_selection_copy(v->doc,&v->selection,buffer,capacity,length);
}

amdt_status amdt_viewer_render(const amdt_viewer *v,int syntax_highlight,amdt_cairo_bitmap **out)
{
    amdt_cairo_render_options options;
    const location *p;
    if(!out) return AMDT_INVALID_ARGUMENT;
    *out=NULL;
    if(!v) return AMDT_INVALID_ARGUMENT;
    options.selection=amdt_viewer_selection(v); options.syntax_highlight=syntax_highlight;
    p=current_const(v);
#ifdef AMDT_WITH_BIDI_SHAPING
    if(v->bidi) {
        amdt_bidi_page_render_options bidi={options.selection,
            v->has_bidi_caret?&v->bidi_caret:NULL,syntax_highlight,v->focus};
        return amdt_cairo_bidi_page_render_ex(v->bidi,v->width,v->height,p->x,p->y,&bidi,out);
    }
#endif
    return amdt_cairo_render_ex(v->page,v->width,v->height,p->x,p->y,&options,out);
}

#ifdef AMDT_WITH_BIDI_SHAPING
/* Keyboard navigation uses current visual positions, never stale stop IDs
 * from a previous geometry. Reveal caret with a clamped scroll, preserving
 * the shared history contract (no new entry, manual Y clears anchor). */
static void reveal_rect(amdt_viewer *v,amdt_bidi_page_caret_rect r)
{
    const location *p=current_const(v);
    uint32_t x=p->x,y=p->y;
    if(r.x<x) x=r.x;
    else if(r.x+r.width>x+v->width) x=r.width>v->width?r.x:r.x+r.width-v->width;
    if(r.y<y) y=r.y;
    else if(r.y+r.height>y+v->height)
        y=r.height>v->height?r.y:r.y+r.height-v->height;
    (void)amdt_viewer_scroll(v,x,y);
}
static void reveal(amdt_viewer *v)
{
    amdt_bidi_page_caret_rect r;
    if(v->has_bidi_caret && amdt_cairo_bidi_page_caret_rect(v->bidi,v->bidi_caret,&r)==AMDT_OK) reveal_rect(v,r);
}
uint32_t amdt_viewer_bidi_focus(const amdt_viewer *v) { return v?v->focus:0; }
amdt_status amdt_viewer_bidi_focus_step(amdt_viewer *v,int direction)
{
    amdt_bidi_page_caret_rect r[16],all;
    const location *p;
    uint32_t i,n=0,from=0,next;
    amdt_status s;
    if(!v || !v->bidi || (direction!=1 && direction!=-1)) return AMDT_INVALID_ARGUMENT;
    p=current_const(v);
    if(v->focus) {
        s=amdt_cairo_bidi_page_target(v->bidi,v->focus,r,16,&n); if(s!=AMDT_OK) return s;
        for(i=0;i<n && i<16;i++) if(r[i].y<p->y+v->height && r[i].y+r[i].height>p->y) from=v->focus;
    }
    s=amdt_cairo_bidi_page_next_target(v->bidi,from,direction,p->y,p->y+v->height,&next);
    if(s==AMDT_INVALID_ARGUMENT) { v->focus=0; return AMDT_OK; } /* no target */
    if(s==AMDT_OK) s=amdt_cairo_bidi_page_target(v->bidi,next,r,16,&n);
    if(s!=AMDT_OK) return s;
    all=r[0];
    for(i=1;i<n && i<16;i++) {
        uint32_t right=all.x+all.width,bottom=all.y+all.height;
        if(r[i].x+r[i].width>right) right=r[i].x+r[i].width;
        if(r[i].y+r[i].height>bottom) bottom=r[i].y+r[i].height;
        all.x=min_u(all.x,r[i].x); all.y=min_u(all.y,r[i].y);
        all.width=right-all.x; all.height=bottom-all.y;
    }
    /* with room for the outline */
    i=min_u(all.x,4); all.x-=i; all.width+=i+4;
    i=min_u(all.y,4); all.y-=i; all.height+=i+4;
    amdt_viewer_cancel(v);
    v->focus=next; reveal_rect(v,all); return AMDT_OK;
}
amdt_status amdt_viewer_bidi_caret_get(const amdt_viewer *v,amdt_bidi_page_position *out)
{
    if(!v || !v->bidi || !out || !v->has_bidi_caret) return AMDT_INVALID_ARGUMENT;
    *out=v->bidi_caret; return AMDT_OK;
}
amdt_status amdt_viewer_bidi_caret_set(amdt_viewer *v,amdt_caret caret,amdt_display_affinity affinity)
{
    amdt_bidi_page_position pos;
    amdt_status s;
    if(!v || !v->bidi) return AMDT_INVALID_ARGUMENT;
    s=amdt_cairo_bidi_page_find_semantic(v->bidi,caret,affinity,&pos);
    if(s!=AMDT_OK) return s;
    amdt_viewer_cancel(v); v->has_selection=0;
    v->bidi_caret=v->bidi_anchor=pos; v->has_bidi_caret=v->has_bidi_anchor=1;
    v->has_preferred_x=0;
    reveal(v); return AMDT_OK;
}
static amdt_status keyboard_move(amdt_viewer *v,int direction,int extend,int vertical)
{
    amdt_bidi_page_position next,anchor;
    amdt_selection range;
    amdt_status s;
    uint32_t goal=0,y;
    if(!v || !v->bidi || (direction!=1 && direction!=-1)) return AMDT_INVALID_ARGUMENT;
    if(!v->has_bidi_caret && v->has_selection &&
       amdt_cairo_bidi_page_find_semantic(v->bidi,v->selection.start,AMDT_DISPLAY_AFTER,&anchor)==AMDT_OK &&
       amdt_cairo_bidi_page_find_semantic(v->bidi,v->selection.end,AMDT_DISPLAY_BEFORE,&next)==AMDT_OK) {
        v->bidi_anchor=anchor; v->bidi_caret=next;
        v->has_bidi_anchor=v->has_bidi_caret=1;
    }
    if(!v->has_bidi_caret) {
        s=amdt_cairo_bidi_page_edge(v->bidi,direction<0,&next);
        if(s!=AMDT_OK) return s; /* no selectable text */
        anchor=next; extend=0;
        if(vertical) {
            s=amdt_cairo_bidi_page_caret_point(v->bidi,next,&goal,&y);
            if(s!=AMDT_OK) return s;
        }
    } else {
        if(vertical) {
            if(v->has_preferred_x) goal=v->preferred_x;
            else {
                s=amdt_cairo_bidi_page_caret_point(v->bidi,v->bidi_caret,&goal,&y);
                if(s!=AMDT_OK) return s;
            }
            s=amdt_cairo_bidi_page_vertical(v->bidi,v->bidi_caret,direction,goal,&next);
        } else s=amdt_cairo_bidi_page_step(v->bidi,v->bidi_caret,direction,&next);
        if(s==AMDT_INVALID_ARGUMENT) {
            amdt_viewer_cancel(v);
            if(!vertical) v->has_preferred_x=0;
            return AMDT_OK; /* document edge */
        }
        if(s!=AMDT_OK) return s;
        anchor=v->has_bidi_anchor?v->bidi_anchor:v->bidi_caret;
    }
    if(extend) {
        s=amdt_cairo_bidi_page_selection(v->bidi,anchor,next,&range);
        if(s!=AMDT_OK) return s;
    }
    amdt_viewer_cancel(v);
    v->bidi_caret=next; v->has_bidi_caret=v->has_bidi_anchor=1;
    v->bidi_anchor=extend?anchor:next;
    v->has_preferred_x=vertical; v->preferred_x=goal;
    v->has_selection=0;
    if(extend) {
        v->selection=range;
        v->has_selection=range.start.node!=range.end.node || range.start.offset!=range.end.offset;
    }
    reveal(v); return AMDT_OK;
}
amdt_status amdt_viewer_bidi_step(amdt_viewer *v,int direction,int extend)
{ return keyboard_move(v,direction,extend,0); }
amdt_status amdt_viewer_bidi_vertical(amdt_viewer *v,int direction,int extend)
{ return keyboard_move(v,direction,extend,1); }
amdt_status amdt_viewer_bidi_select_all(amdt_viewer *v)
{
    amdt_selection range;
    amdt_status s;
    if(!v || !v->bidi) return AMDT_INVALID_ARGUMENT;
    s=amdt_cairo_bidi_page_select_all(v->bidi,&range);
    if(s!=AMDT_OK) return s;
    return amdt_viewer_selection_set(v,&range);
}
static int word_byte(char c)
{
    unsigned char u=(unsigned char)c;
    return u>=0x80 || u=='_' || (u>='0' && u<='9') || ((u|32u)>='a' && (u|32u)<='z');
}
amdt_status amdt_viewer_bidi_select_word(amdt_viewer *v,int32_t x,int32_t y)
{
    const location *p;
    amdt_bidi_page_position at;
    amdt_caret caret;
    amdt_selection range;
    amdt_view text;
    uint32_t start,end;
    amdt_status s;
    if(!v || !v->bidi) return AMDT_INVALID_ARGUMENT;
    s=amdt_viewer_selection_set(v,NULL);
    if(s!=AMDT_OK || !inside(v,x,y)) return s;
    p=current_const(v);
    s=amdt_cairo_bidi_page_caret_at(v->bidi,x,y,p->x,p->y,&at);
    if(s==AMDT_OK) s=amdt_cairo_bidi_page_semantic(v->bidi,at,&caret);
    if(s!=AMDT_OK) return s==AMDT_INVALID_ARGUMENT?AMDT_OK:s; /* no text there */
    text=amdt_string(v->doc,amdt_get_node(v->doc,caret.node)->text);
    start=end=caret.offset;
    while(start && word_byte(text.data[start-1])) --start;
    while(end<text.length && word_byte(text.data[end])) ++end;
    if(start==end) return AMDT_OK;
    s=amdt_selection_init(v->doc,(amdt_caret){caret.node,start},(amdt_caret){caret.node,end},&range);
    return s==AMDT_OK?amdt_viewer_selection_set(v,&range):s;
}
#endif
