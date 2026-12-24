#include "amdt_controller.h"

#include <stdlib.h>
#include <string.h>

#define VIEW_LIMIT 4096u
#define SCROLL_LIMIT (0x3fffffffu/64u)

typedef struct {
    uint32_t x,y,anchor; /* AMDT_NONE = pixel location; 0 = document start */
} location;

struct amdt_viewer {
    const amdt_document *doc;
    const amdt_page_ops *ops;
    void *context,*page;
    amdt_page_position caret,anchor;
    int has_caret,has_anchor;
    uint32_t preferred_x;
    int has_preferred_x;
    uint32_t focus,hover; /* 0 = none */
    uint32_t width,height,max_x,max_y;
    location history[AMDT_VIEWER_HISTORY_LIMIT];
    unsigned count,index;
    amdt_selection selection;
    int has_selection;
    struct {
        int active,dragged,has_caret;
        int32_t x,y;
        amdt_action action;
        amdt_page_position position;
    } press;
};

static uint32_t min_u(uint32_t a,uint32_t b) { return a<b?a:b; }
static uint32_t scroll_max(uint32_t natural,uint32_t visible)
{ return natural>visible?min_u(natural-visible,SCROLL_LIMIT):0; }

static location *current(amdt_viewer *v) { return &v->history[v->index]; }
static const location *current_const(const amdt_viewer *v) { return &v->history[v->index]; }

/* Does this page have a caret and a keyboard? */
static int keyboard(const amdt_viewer *v) { return v && v->ops->step; }

static void limits(amdt_viewer *v)
{
    v->max_x=scroll_max(v->ops->width(v->page),v->width);
    v->max_y=scroll_max(v->ops->height(v->page),v->height);
}

static void restore(amdt_viewer *v)
{
    location *p=current(v);
    if(p->anchor!=AMDT_NONE) {
        amdt_navigation nav={AMDT_NAV_ANCHOR,v->doc,{NULL,0},p->anchor};
        uint32_t y;
        if(v->ops->anchor_scroll(v->page,&nav,&y)) p->y=y;
        else p->anchor=AMDT_NONE;
    }
    p->x=min_u(p->x,v->max_x); p->y=min_u(p->y,v->max_y);
}

static amdt_status size_status(uint32_t w,uint32_t h)
{
    if(!w || !h) return AMDT_INVALID_ARGUMENT;
    return w>VIEW_LIMIT || h>VIEW_LIMIT?AMDT_LIMIT:AMDT_OK;
}

amdt_status amdt_viewer_create_page(const amdt_document *doc,const amdt_page_ops *ops,void *context,
                                    uint32_t width,uint32_t height,amdt_viewer **out)
{
    amdt_viewer *v=NULL;
    amdt_status status;
    if(!ops) return AMDT_INVALID_ARGUMENT;
    if(out) *out=NULL;
    status=doc && out?size_status(width,height):AMDT_INVALID_ARGUMENT;
    if(status==AMDT_OK && !(v=calloc(1,sizeof(*v)))) status=AMDT_OUT_OF_MEMORY;
    if(status==AMDT_OK) status=ops->build(context,doc,width,NULL,&v->page);
    if(status!=AMDT_OK) { free(v); ops->free_context(context); return status; }
    v->doc=doc; v->ops=ops; v->context=context; v->width=width; v->height=height;
    v->count=1; v->history[0].anchor=0;
    limits(v); *out=v; return AMDT_OK;
}

void amdt_viewer_free(amdt_viewer *v)
{
    if(v) {
        v->ops->free_page(v->page); v->ops->free_context(v->context); free(v);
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

const void *amdt_viewer_page_of(const amdt_viewer *v,const amdt_page_ops *ops)
{ return v && v->ops==ops?v->page:NULL; }

void amdt_viewer_cancel(amdt_viewer *v)
{ if(v) memset(&v->press,0,sizeof(v->press)); }

static int remap_position(const amdt_viewer *v,const void *next,amdt_page_position pos,amdt_page_position *out)
{
    amdt_caret caret;
    if(v->ops->semantic(v->page,pos,&caret)!=AMDT_OK) return 0;
    return v->ops->find_semantic(next,caret,pos.position.affinity,out)==AMDT_OK;
}
static amdt_status rebuild(amdt_viewer *v,uint32_t width)
{
    void *next=NULL;
    amdt_page_position caret,anchor;
    int has_caret,has_anchor;
    amdt_status s=v->ops->build(v->context,v->doc,width,v->page,&next);
    if(s!=AMDT_OK) return s; /* No state changed until next is complete. */
    has_caret=v->has_caret && remap_position(v,next,v->caret,&caret);
    has_anchor=v->has_anchor && remap_position(v,next,v->anchor,&anchor);
    v->ops->free_page(v->page); v->page=next;
    v->has_caret=has_caret; v->has_anchor=has_anchor && has_caret;
    v->has_preferred_x=0;
    if(has_caret) v->caret=caret;
    if(v->has_anchor) v->anchor=anchor;
    return AMDT_OK;
}
amdt_status amdt_viewer_resize(amdt_viewer *v,uint32_t width,uint32_t height)
{
    amdt_status status=size_status(width,height);
    if(!v) return AMDT_INVALID_ARGUMENT;
    if(status!=AMDT_OK) return status;
    if(width==v->width && height==v->height) return AMDT_OK;
    if(width!=v->width) {
        status=rebuild(v,width);
        if(status!=AMDT_OK) return status;
    }
    amdt_viewer_cancel(v); v->hover=0;
    v->width=width; v->height=height;
    limits(v); restore(v); return AMDT_OK;
}

/* How far below the first line of the view its text begins. */
typedef struct { amdt_caret at; int64_t below; int known; } place;
static place top_of(const amdt_viewer *v,const location *l)
{
    place p={{AMDT_NONE,0},0,0};
    amdt_page_position pos;
    amdt_page_rect r;
    if(l->anchor!=AMDT_NONE || !l->y || !keyboard(v)) return p;
    if(v->ops->caret_at(v->page,0,0,0,l->y,&pos)!=AMDT_OK || v->ops->semantic(v->page,pos,&p.at)!=AMDT_OK ||
       v->ops->caret_rect(v->page,pos,&r)!=AMDT_OK) return p;
    p.below=(int64_t)l->y-r.y; p.known=1; return p;
}
void *amdt_viewer_context_of(const amdt_viewer *v,const amdt_page_ops *ops)
{ return v && v->ops==ops ? v->context : NULL; }

amdt_status amdt_viewer_refresh(amdt_viewer *v)
{
    place top[AMDT_VIEWER_HISTORY_LIMIT];
    amdt_status status;
    unsigned i;
    if(!v) return AMDT_INVALID_ARGUMENT;
    for(i=0;i<v->count;++i) top[i]=top_of(v,&v->history[i]);
    status=rebuild(v,v->width);
    if(status!=AMDT_OK) return status;
    for(i=0;i<v->count;++i) {
        amdt_page_position pos;
        amdt_page_rect r;
        if(!top[i].known || v->ops->find_semantic(v->page,top[i].at,AMDT_DISPLAY_AFTER,&pos)!=AMDT_OK ||
           v->ops->caret_rect(v->page,pos,&r)!=AMDT_OK) continue;
        v->history[i].y=r.y+top[i].below>0?(uint32_t)(r.y+top[i].below):0;
    }
    amdt_viewer_cancel(v); v->hover=0;
    limits(v); restore(v); return AMDT_OK;
}

amdt_status amdt_viewer_scroll(amdt_viewer *v,uint32_t x,uint32_t y)
{
    location *p;
    if(!v) return AMDT_INVALID_ARGUMENT;
    p=current(v); x=min_u(x,v->max_x); y=min_u(y,v->max_y);
    if(x!=p->x || y!=p->y) { amdt_viewer_cancel(v); v->hover=0; }
    if(y!=p->y) p->anchor=AMDT_NONE;
    p->x=x; p->y=y; return AMDT_OK;
}

int amdt_viewer_back(amdt_viewer *v)
{
    if(!v || !v->index) return 0;
    amdt_viewer_cancel(v); v->hover=0; --v->index; restore(v); return 1;
}
int amdt_viewer_forward(amdt_viewer *v)
{
    if(!v || v->index+1>=v->count) return 0;
    amdt_viewer_cancel(v); v->hover=0; ++v->index; restore(v); return 1;
}

static int inside(const amdt_viewer *v,int32_t x,int32_t y)
{ return x>=0 && y>=0 && (uint32_t)x<v->width && (uint32_t)y<v->height; }

static amdt_status hit(amdt_viewer *v,int32_t x,int32_t y,amdt_action *a)
{
    const location *p=current_const(v);
    return v->ops->action_at(v->page,v->width,v->height,x,y,p->x,p->y,a);
}

amdt_status amdt_viewer_down(amdt_viewer *v,int32_t x,int32_t y)
{
    const location *p;
    amdt_action a;
    int has_caret=0;
    amdt_status status;
    if(!v) return AMDT_INVALID_ARGUMENT;
    amdt_viewer_cancel(v);
    v->focus=v->hover=0;
    if(!inside(v,x,y)) return AMDT_OK;
    status=hit(v,x,y,&a);
    if(status!=AMDT_OK) return status;
    p=current_const(v);
    if(a.kind!=AMDT_ACTION_COPY_CODE) {
        status=v->ops->caret_at(v->page,x,y,p->x,p->y,&v->press.position);
        has_caret=status==AMDT_OK;
        if(status!=AMDT_OK && status!=AMDT_INVALID_ARGUMENT) return status;
    }
    if(a.kind!=AMDT_ACTION_NONE) v->hover=a.node;
    v->press.active=1; v->press.x=x; v->press.y=y; v->press.action=a;
    v->press.has_caret=has_caret;
    v->has_preferred_x=0;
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
    amdt_page_position to;
    amdt_selection range;
    amdt_status status;
    if(!v) return AMDT_INVALID_ARGUMENT;
    if(!v->press.active || (scroll_tick && inside(v,x,y))) return AMDT_OK;
    if(delta(x,v->press.x)>=AMDT_VIEWER_DRAG_THRESHOLD ||
       delta(y,v->press.y)>=AMDT_VIEWER_DRAG_THRESHOLD) { v->press.dragged=1; v->hover=0; }
    if(!v->press.dragged || !v->press.has_caret) return AMDT_OK;
    p=current(v); sx=p->x; sy=p->y;
    if(scroll_tick) {
        sx=drag_axis(sx,v->max_x,v->width,x);
        sy=drag_axis(sy,v->max_y,v->height,y);
    }
    /* Choose the endpoint at the edge of the prospective viewport. */
    if(x<0) x=0; else if((uint32_t)x>=v->width) x=(int32_t)v->width-1;
    if(y<0) y=0; else if((uint32_t)y>=v->height) y=(int32_t)v->height-1;
    status=v->ops->caret_at(v->page,x,y,sx,sy,&to);
    if(status==AMDT_OK) status=v->ops->selection(v->page,v->press.position,to,&range);
    if(status!=AMDT_OK) { amdt_viewer_cancel(v); return status; }
    if(keyboard(v)) {
        v->caret=to; v->anchor=v->press.position;
        v->has_caret=v->has_anchor=1;
    }
    v->has_preferred_x=0;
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
        if(!v->ops->anchor_scroll(v->page,&nav,&y)) return AMDT_RENDER_ERROR;
        y=min_u(y,v->max_y);
        if(p->anchor!=nav.anchor || p->x!=0 || p->y!=y) {
            /* Preserve the current location, truncate forward branch, evict
             * oldest when full. Distinct anchors may clamp to the same Y. */
            if(v->index+1==AMDT_VIEWER_HISTORY_LIMIT) {
                memmove(v->history,v->history+1,(AMDT_VIEWER_HISTORY_LIMIT-1)*sizeof(location));
                --v->index;
            }
            ++v->index; v->count=v->index+1;
            *current(v)=(location){0,y,nav.anchor}; v->hover=0;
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
        if(keyboard(v)) {
            const location *p=current_const(v);
            v->has_caret=v->ops->caret_at(v->page,x,y,p->x,p->y,&v->caret)==AMDT_OK;
            v->has_anchor=v->has_caret;
            if(v->has_caret) v->anchor=v->caret;
        }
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
    v->has_caret=v->has_anchor=0; /* caller range has no visual affinity */
    v->has_preferred_x=0;
    return AMDT_OK;
}

amdt_status amdt_viewer_copy_selection(const amdt_viewer *v,char *buffer,size_t capacity,size_t *length)
{
    if(!v || !v->has_selection) { if(length) *length=0; return AMDT_INVALID_ARGUMENT; }
    return amdt_selection_copy(v->doc,&v->selection,buffer,capacity,length);
}

/* Keyboard navigation uses current visual positions, never stale stop IDs
 * from a previous geometry. Reveal caret with a clamped scroll, preserving
 * the shared history contract (no new entry, manual Y clears anchor). */
static void reveal_rect(amdt_viewer *v,amdt_page_rect r)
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
    amdt_page_rect r;
    if(v->has_caret && v->ops->caret_rect(v->page,v->caret,&r)==AMDT_OK) reveal_rect(v,r);
}
uint32_t amdt_viewer_focus(const amdt_viewer *v) { return v?v->focus:0; }
amdt_status amdt_viewer_hover(amdt_viewer *v,int32_t x,int32_t y)
{
    amdt_action a;
    amdt_status s;
    if(!v) return AMDT_INVALID_ARGUMENT;
    if(v->press.active) return AMDT_OK;
    v->hover=0;
    if(!inside(v,x,y)) return AMDT_OK;
    s=hit(v,x,y,&a);
    if(s==AMDT_OK && a.kind!=AMDT_ACTION_NONE) v->hover=a.node;
    return s;
}
uint32_t amdt_viewer_outlined(const amdt_viewer *v) { return !v?0:v->hover?v->hover:v->focus; }
uint32_t amdt_viewer_pressed(const amdt_viewer *v)
{ return v && v->press.active && !v->press.dragged && v->press.action.kind!=AMDT_ACTION_NONE?v->press.action.node:0; }
amdt_status amdt_viewer_pressed_boxes(const amdt_viewer *v,amdt_page_rect *out,uint32_t cap,uint32_t *count)
{
    if(!v || !out || !cap || !count) return AMDT_INVALID_ARGUMENT;
    *count=0;
    if(!keyboard(v) || !amdt_viewer_pressed(v)) return AMDT_OK;
    if(v->press.action.kind==AMDT_ACTION_COPY_CODE && v->ops->button)
        return v->ops->button(v->page,v->press.action.node,out,count);
    return v->ops->target(v->page,v->press.action.node,out,cap,count);
}
amdt_status amdt_viewer_focus_step(amdt_viewer *v,int direction)
{
    amdt_page_rect r[16],all;
    const location *p;
    uint32_t i,n=0,from=0,next;
    amdt_status s;
    if(!keyboard(v) || (direction!=1 && direction!=-1)) return AMDT_INVALID_ARGUMENT;
    p=current_const(v);
    if(v->focus) {
        s=v->ops->target(v->page,v->focus,r,16,&n); if(s!=AMDT_OK) return s;
        for(i=0;i<n && i<16;i++) if(r[i].y<p->y+v->height && r[i].y+r[i].height>p->y) from=v->focus;
    }
    s=v->ops->next_target(v->page,from,direction,p->y,p->y+v->height,&next);
    if(s==AMDT_INVALID_ARGUMENT) { v->focus=0; return AMDT_OK; } /* no target */
    if(s==AMDT_OK) s=v->ops->target(v->page,next,r,16,&n);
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
    v->hover=0; v->focus=next; reveal_rect(v,all); return AMDT_OK;
}
amdt_status amdt_viewer_caret_get(const amdt_viewer *v,amdt_page_position *out)
{
    if(!keyboard(v) || !out || !v->has_caret) return AMDT_INVALID_ARGUMENT;
    *out=v->caret; return AMDT_OK;
}
amdt_status amdt_viewer_caret_set(amdt_viewer *v,amdt_caret caret,amdt_display_affinity affinity)
{
    amdt_page_position pos;
    amdt_status s;
    if(!keyboard(v)) return AMDT_INVALID_ARGUMENT;
    s=v->ops->find_semantic(v->page,caret,affinity,&pos);
    if(s!=AMDT_OK) return s;
    amdt_viewer_cancel(v); v->has_selection=0;
    v->caret=v->anchor=pos; v->has_caret=v->has_anchor=1;
    v->has_preferred_x=0;
    reveal(v); return AMDT_OK;
}
static amdt_status keyboard_move(amdt_viewer *v,int direction,int extend,int vertical)
{
    amdt_page_position next,anchor;
    amdt_selection range;
    amdt_status s;
    uint32_t goal=0,y;
    if(!keyboard(v) || (direction!=1 && direction!=-1)) return AMDT_INVALID_ARGUMENT;
    if(!v->has_caret && v->has_selection &&
       v->ops->find_semantic(v->page,v->selection.start,AMDT_DISPLAY_AFTER,&anchor)==AMDT_OK &&
       v->ops->find_semantic(v->page,v->selection.end,AMDT_DISPLAY_BEFORE,&next)==AMDT_OK) {
        v->anchor=anchor; v->caret=next;
        v->has_anchor=v->has_caret=1;
    }
    if(!v->has_caret) {
        s=v->ops->edge(v->page,direction<0,&next);
        if(s!=AMDT_OK) return s; /* no selectable text */
        anchor=next; extend=0;
        if(vertical) {
            s=v->ops->caret_point(v->page,next,&goal,&y);
            if(s!=AMDT_OK) return s;
        }
    } else {
        if(vertical) {
            if(v->has_preferred_x) goal=v->preferred_x;
            else {
                s=v->ops->caret_point(v->page,v->caret,&goal,&y);
                if(s!=AMDT_OK) return s;
            }
            s=v->ops->vertical(v->page,v->caret,direction,goal,&next);
        } else s=v->ops->step(v->page,v->caret,direction,&next);
        if(s==AMDT_INVALID_ARGUMENT) {
            amdt_viewer_cancel(v);
            if(!vertical) v->has_preferred_x=0;
            return AMDT_OK; /* document edge */
        }
        if(s!=AMDT_OK) return s;
        anchor=v->has_anchor?v->anchor:v->caret;
    }
    if(extend) {
        s=v->ops->selection(v->page,anchor,next,&range);
        if(s!=AMDT_OK) return s;
    }
    amdt_viewer_cancel(v);
    v->caret=next; v->has_caret=v->has_anchor=1;
    v->anchor=extend?anchor:next;
    v->has_preferred_x=vertical; v->preferred_x=goal;
    v->has_selection=0;
    if(extend) {
        v->selection=range;
        v->has_selection=range.start.node!=range.end.node || range.start.offset!=range.end.offset;
    }
    reveal(v); return AMDT_OK;
}
amdt_status amdt_viewer_step(amdt_viewer *v,int direction,int extend)
{ return keyboard_move(v,direction,extend,0); }
amdt_status amdt_viewer_vertical(amdt_viewer *v,int direction,int extend)
{ return keyboard_move(v,direction,extend,1); }
amdt_status amdt_viewer_select_all(amdt_viewer *v)
{
    amdt_selection range;
    amdt_status s;
    if(!keyboard(v)) return AMDT_INVALID_ARGUMENT;
    s=v->ops->select_all(v->page,&range);
    if(s!=AMDT_OK) return s;
    return amdt_viewer_selection_set(v,&range);
}
amdt_status amdt_viewer_place(const amdt_viewer *v,amdt_selection *out)
{
    const location *p;
    amdt_page_position at;
    amdt_caret caret={0,0};
    if(!keyboard(v) || !out) return AMDT_INVALID_ARGUMENT;
    if(v->has_selection) { *out=v->selection; return AMDT_OK; }
    p=current_const(v);
    if((p->x || p->y) && (v->ops->caret_at(v->page,0,0,p->x,p->y,&at)!=AMDT_OK ||
                          v->ops->semantic(v->page,at,&caret)!=AMDT_OK)) caret=(amdt_caret){0,0};
    *out=(amdt_selection){v->doc,caret,caret};
    return AMDT_OK;
}
void amdt_viewer_history_get(const amdt_viewer *v,amdt_viewer_history *out)
{
    unsigned i;
    amdt_page_position at;
    const location *p;
    memset(out,0,sizeof(*out));
    if(!v) return;
    out->width=v->width; out->count=v->index+1; out->focus=v->focus;
    for(i=0;i<out->count;++i) {
        out->place[i].x=v->history[i].x; out->place[i].y=v->history[i].y; out->place[i].anchor=v->history[i].anchor;
    }
    p=current_const(v);
    if(v->ops->caret_at && (v->ops->caret_at(v->page,0,0,p->x,p->y,&at)!=AMDT_OK ||
                            v->ops->semantic(v->page,at,&out->top)!=AMDT_OK)) out->top=(amdt_caret){0,0};
}
static int leads(const amdt_viewer *v,uint32_t anchor)
{
    const amdt_node *n=amdt_get_node(v->doc,anchor);
    return !anchor || (n && n->kind<=AMDT_TABLE_CELL);
}
void amdt_viewer_history_set(amdt_viewer *v,const amdt_viewer_history *in)
{
    unsigned i;
    location *p;
    amdt_page_position at;
    amdt_page_rect r;
    if(!v || !in || !in->count || in->count>AMDT_VIEWER_HISTORY_LIMIT) return;
    amdt_viewer_cancel(v); v->hover=0;
    for(i=0;i<in->count;++i) {
        v->history[i]=(location){in->place[i].x,in->place[i].y,in->place[i].anchor};
        if(v->history[i].anchor!=AMDT_NONE && !leads(v,v->history[i].anchor)) v->history[i].anchor=AMDT_NONE;
    }
    v->count=in->count; v->index=in->count-1; p=current(v);
    if(in->width!=v->width && p->anchor==AMDT_NONE && in->top.node && v->ops->find_semantic &&
       v->ops->find_semantic(v->page,in->top,AMDT_DISPLAY_AFTER,&at)==AMDT_OK &&
       v->ops->caret_rect(v->page,at,&r)==AMDT_OK) p->y=r.y;
    v->focus=amdt_action_for_node(v->doc,in->focus).kind!=AMDT_ACTION_NONE?in->focus:0;
    restore(v);
}
void amdt_viewer_begin(amdt_viewer *v,uint32_t heading)
{
    if(!v || !leads(v,heading)) return;
    amdt_viewer_cancel(v); v->hover=0;
    *current(v)=(location){0,0,heading}; restore(v);
}
amdt_status amdt_viewer_show(amdt_viewer *v,const amdt_selection *range)
{
    amdt_page_position from,to;
    amdt_page_rect r,end;
    amdt_status s;
    uint32_t above;
    if(!keyboard(v) || !range) return AMDT_INVALID_ARGUMENT;
    s=amdt_viewer_selection_set(v,range);
    if(s==AMDT_OK) s=v->ops->find_semantic(v->page,range->start,AMDT_DISPLAY_AFTER,&from);
    if(s==AMDT_OK) s=v->ops->caret_rect(v->page,from,&r);
    if(s!=AMDT_OK) return s;
    v->focus=v->hover=0;
    if(v->ops->find_semantic(v->page,range->end,AMDT_DISPLAY_BEFORE,&to)==AMDT_OK &&
       v->ops->caret_rect(v->page,to,&end)==AMDT_OK && end.y==r.y && end.x>r.x) r.width=end.x+end.width-r.x;
    if(r.width>v->width) r.width=v->width;
    above=min_u(r.y,2*r.height);
    if(5*r.height<v->height) { r.y-=above; r.height+=above+2*r.height; }
    reveal_rect(v,r); return AMDT_OK;
}
static int word_byte(char c)
{
    unsigned char u=(unsigned char)c;
    return u>=0x80 || u=='_' || (u>='0' && u<='9') || ((u|32u)>='a' && (u|32u)<='z');
}
amdt_status amdt_viewer_select_word(amdt_viewer *v,int32_t x,int32_t y)
{
    const location *p;
    amdt_page_position at;
    amdt_caret caret;
    amdt_selection range;
    amdt_view text;
    uint32_t start,end;
    amdt_status s;
    if(!keyboard(v)) return AMDT_INVALID_ARGUMENT;
    s=amdt_viewer_selection_set(v,NULL);
    if(s!=AMDT_OK || !inside(v,x,y)) return s;
    p=current_const(v);
    s=v->ops->caret_at(v->page,x,y,p->x,p->y,&at);
    if(s==AMDT_OK) s=v->ops->semantic(v->page,at,&caret);
    if(s!=AMDT_OK) return s==AMDT_INVALID_ARGUMENT?AMDT_OK:s; /* no text there */
    text=amdt_string(v->doc,amdt_get_node(v->doc,caret.node)->text);
    start=end=caret.offset;
    while(start && word_byte(text.data[start-1])) --start;
    while(end<text.length && word_byte(text.data[end])) ++end;
    if(start==end) return AMDT_OK;
    s=amdt_selection_init(v->doc,(amdt_caret){caret.node,start},(amdt_caret){caret.node,end},&range);
    return s==AMDT_OK?amdt_viewer_selection_set(v,&range):s;
}
