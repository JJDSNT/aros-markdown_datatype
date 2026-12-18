#include "amdt_bidi_geometry.h"
#include <stdlib.h>

struct amdt_bidi_geometry {
    const amdt_display *display;
    uint32_t length,line_count,cluster_count,stop_count,cluster_cap,stop_cap;
    amdt_bidi_visual_line *lines;
    amdt_bidi_visual_cluster *clusters;
    amdt_bidi_visual_stop *stops;
};

static uint8_t mask(amdt_display_affinity affinity)
{
    return affinity==AMDT_DISPLAY_BEFORE?AMDT_VISUAL_BEFORE:
           affinity==AMDT_DISPLAY_AFTER?AMDT_VISUAL_AFTER:0;
}
void amdt_bidi_geometry_free(amdt_bidi_geometry *g)
{
    if(g) { free(g->lines); free(g->clusters); free(g->stops); free(g); }
}
uint32_t amdt_bidi_geometry_line_count(const amdt_bidi_geometry *g) { return g?g->line_count:0; }
uint32_t amdt_bidi_geometry_cluster_count(const amdt_bidi_geometry *g) { return g?g->cluster_count:0; }
uint32_t amdt_bidi_geometry_stop_count(const amdt_bidi_geometry *g) { return g?g->stop_count:0; }
const amdt_bidi_visual_line *amdt_bidi_geometry_line(const amdt_bidi_geometry *g,uint32_t i)
{ return g && i<g->line_count?&g->lines[i]:NULL; }
const amdt_bidi_visual_cluster *amdt_bidi_geometry_cluster(const amdt_bidi_geometry *g,uint32_t i)
{ return g && i<g->cluster_count?&g->clusters[i]:NULL; }
const amdt_bidi_visual_stop *amdt_bidi_geometry_stop(const amdt_bidi_geometry *g,uint32_t i)
{ return g && i<g->stop_count?&g->stops[i]:NULL; }

/* Consecutive coincident stops at the same logical boundary share one
 * visual position and retain both affinities. Different logical offsets
 * at the same x (direction transition or zero width) remain distinct. */
static uint32_t add_stop(amdt_bidi_geometry *g,uint32_t line,uint32_t x,uint32_t offset,
                         amdt_display_affinity affinity)
{
    amdt_bidi_visual_stop *s;
    if(g->stop_count) {
        s=&g->stops[g->stop_count-1];
        if(s->line==line && s->x==x && s->offset==offset) {
            s->affinities|=mask(affinity); return g->stop_count-1;
        }
    }
    if(g->stop_count>=g->stop_cap) return AMDT_NONE;
    s=&g->stops[g->stop_count];
    s->line=line; s->x=x; s->offset=offset; s->affinities=mask(affinity);
    return g->stop_count++;
}
static amdt_status add_item(amdt_bidi_geometry *g,uint32_t line,
                            const amdt_bidi_wrapped_line *w,const amdt_bidi_shaped_item *item,
                            unsigned char *covered)
{
    const amdt_hb_run *run=item->run;
    uint32_t j=0,x=g->lines[line].x+item->x,previous=item->length;
    uint32_t end_visible=w->offset+w->visible_length,end_consumed=w->offset+w->length;
    uint32_t item_end=item->offset+item->length;
    int rtl=item->level&1;
    if(!run || !run->count || !item->length || item->offset<w->offset || item_end>end_visible ||
       run->x_advance<0 || run->x_advance>UINT32_MAX-x) return AMDT_RENDER_ERROR;
    while(j<run->count) {
        uint32_t start=run->glyphs[j].cluster,end,k;
        int64_t advance=0;
        amdt_bidi_visual_cluster *c;
        do { advance+=run->glyphs[j++].x_advance; } while(j<run->count && run->glyphs[j].cluster==start);
        end=rtl?previous:(j<run->count?run->glyphs[j].cluster:item->length);
        if(start>=end || end>item->length || advance<0 || advance>UINT32_MAX-x ||
           g->cluster_count>=g->cluster_cap) return AMDT_RENDER_ERROR;
        previous=start;
        for(k=item->offset+start;k<item->offset+end;k++) {
            if(covered[k-w->offset]++) return AMDT_RENDER_ERROR;
        }
        c=&g->clusters[g->cluster_count++];
        c->line=line; c->x=x; c->width=(uint32_t)advance;
        c->offset=item->offset+start; c->length=end-start;
        c->link=item->link; c->image=item->image; c->level=item->level;
        /* Represent the hidden consumed end at the visual position of
         * the logical visible end, ordered outside the visible range. */
        if(rtl && item->offset+end==end_visible && end_consumed>end_visible)
            if(add_stop(g,line,x,end_consumed,AMDT_DISPLAY_BEFORE)==AMDT_NONE) return AMDT_LIMIT;
        c->left_stop=add_stop(g,line,x,rtl?item->offset+end:item->offset+start,
                              rtl?AMDT_DISPLAY_BEFORE:AMDT_DISPLAY_AFTER);
        x+=c->width;
        c->right_stop=add_stop(g,line,x,rtl?item->offset+start:item->offset+end,
                               rtl?AMDT_DISPLAY_AFTER:AMDT_DISPLAY_BEFORE);
        if(c->left_stop==AMDT_NONE || c->right_stop==AMDT_NONE) return AMDT_LIMIT;
        if(!rtl && item->offset+end==end_visible && end_consumed>end_visible)
            if(add_stop(g,line,x,end_consumed,AMDT_DISPLAY_BEFORE)==AMDT_NONE) return AMDT_LIMIT;
    }
    if(x!=g->lines[line].x+item->x+(uint32_t)run->x_advance) return AMDT_RENDER_ERROR;
    return AMDT_OK;
}
amdt_status amdt_bidi_geometry_build(const amdt_bidi_wrapped *w,const amdt_display *display,
                                    amdt_bidi_geometry **out)
{
    amdt_bidi_geometry *g=NULL;
    unsigned char *covered=NULL;
    uint32_t i,j,n,offset=0,clusters=0;
    amdt_status status=AMDT_OUT_OF_MEMORY;
    if(!out) return AMDT_INVALID_ARGUMENT;
    *out=NULL;
    if(!w || !display || amdt_bidi_wrap_display(w)!=display) return AMDT_INVALID_ARGUMENT;
    n=amdt_bidi_wrap_count(w);
    for(i=0;i<n;i++) {
        const amdt_bidi_wrapped_line *l=amdt_bidi_wrap_get(w,i);
        for(j=0;j<amdt_bidi_shaped_count(l->shaped);j++) {
            const amdt_hb_run *run=amdt_bidi_shaped_get(l->shaped,j)->run;
            uint32_t k;
            if(!run) return AMDT_RENDER_ERROR;
            for(k=0;k<run->count;k++) if(!k || run->glyphs[k].cluster!=run->glyphs[k-1].cluster) {
                if(clusters==AMDT_BIDI_GEOMETRY_CLUSTER_LIMIT) return AMDT_LIMIT;
                clusters++;
            }
        }
    }
    g=calloc(1,sizeof(*g));
    if(!g) goto fail;
    g->display=display; g->length=(uint32_t)amdt_display_text(display).length;
    g->line_count=n; g->cluster_cap=clusters; g->stop_cap=2u*clusters+2u*n;
    if(g->stop_cap>AMDT_BIDI_GEOMETRY_STOP_LIMIT) { status=AMDT_LIMIT; goto fail; }
    if(n) {
        g->lines=calloc(n,sizeof(*g->lines)); g->stops=malloc((size_t)g->stop_cap*sizeof(*g->stops));
        covered=malloc(g->length?g->length:1);
        if(!g->lines || !g->stops || !covered) goto fail;
    }
    if(clusters) {
        g->clusters=malloc((size_t)clusters*sizeof(*g->clusters));
        if(!g->clusters) goto fail;
    }
    for(i=0;i<n;i++) {
        const amdt_bidi_wrapped_line *l=amdt_bidi_wrap_get(w,i);
        amdt_bidi_visual_line *line=&g->lines[i];
        uint64_t h=(uint64_t)l->ascent+l->descent;
        uint32_t width=0,k;
        if(l->offset!=offset || !l->length || l->length>g->length-offset ||
           l->visible_length>l->length || h>UINT32_MAX-l->y || !h) {
            status=AMDT_RENDER_ERROR; goto fail;
        }
        line->x=amdt_bidi_wrap_origin(w,i); line->y=l->y; line->width=l->width;
        if(line->width>UINT32_MAX-line->x) { status=AMDT_LIMIT; goto fail; }
        line->height=(uint32_t)h; line->offset=l->offset; line->length=l->length;
        line->visible_length=l->visible_length;
        line->first_cluster=g->cluster_count; line->first_stop=g->stop_count;
        if(!l->visible_length) {
            if(l->shaped) { status=AMDT_RENDER_ERROR; goto fail; }
            if(add_stop(g,i,line->x,l->offset,AMDT_DISPLAY_AFTER)==AMDT_NONE ||
               add_stop(g,i,line->x,l->offset+l->length,AMDT_DISPLAY_BEFORE)==AMDT_NONE) {
                status=AMDT_LIMIT; goto fail;
            }
        } else {
            if(!l->shaped) { status=AMDT_RENDER_ERROR; goto fail; }
            for(k=0;k<l->visible_length;k++) covered[k]=0;
            for(j=0;j<amdt_bidi_shaped_count(l->shaped);j++) {
                const amdt_bidi_shaped_item *item=amdt_bidi_shaped_get(l->shaped,j);
                if(!item->run || item->x!=width || item->run->x_advance<0 ||
                   item->run->x_advance>l->width-width) { status=AMDT_RENDER_ERROR; goto fail; }
                status=add_item(g,i,l,item,covered);
                if(status!=AMDT_OK) goto fail;
                width+=(uint32_t)item->run->x_advance;
            }
            for(k=0;k<l->visible_length;k++) if(!covered[k]) { status=AMDT_RENDER_ERROR; goto fail; }
            if(width!=l->width) { status=AMDT_RENDER_ERROR; goto fail; }
        }
        line->cluster_count=g->cluster_count-line->first_cluster;
        line->stop_count=g->stop_count-line->first_stop;
        offset+=l->length;
    }
    if(offset!=g->length || g->cluster_count!=clusters) { status=AMDT_RENDER_ERROR; goto fail; }
    free(covered); *out=g; return AMDT_OK;
fail:
    free(covered); amdt_bidi_geometry_free(g); return status;
}
static int position_valid(const amdt_bidi_geometry *g,amdt_bidi_visual_position pos)
{
    return g && pos.stop<g->stop_count && (g->stops[pos.stop].affinities&mask(pos.affinity));
}
static amdt_display_affinity prefer(const amdt_bidi_visual_stop *s,amdt_display_affinity affinity)
{
    return s->affinities&mask(affinity)?affinity:
           (s->affinities&AMDT_VISUAL_AFTER?AMDT_DISPLAY_AFTER:AMDT_DISPLAY_BEFORE);
}
static uint32_t line_at(const amdt_bidi_geometry *g,int64_t y,int nearest)
{
    uint32_t lo=0,hi=g->line_count;
    if(!hi) return AMDT_NONE;
    while(lo<hi) {
        uint32_t mid=lo+(hi-lo)/2;
        const amdt_bidi_visual_line *l=&g->lines[mid];
        if(y>=(int64_t)l->y+l->height) lo=mid+1; else hi=mid;
    }
    if(lo<g->line_count && y>=g->lines[lo].y) return lo;
    if(!nearest) return AMDT_NONE;
    if(!lo) return 0;
    if(lo==g->line_count) return lo-1;
    /* Here y lies in the finite gap: subtraction cannot overflow. */
    return y-((int64_t)g->lines[lo-1].y+g->lines[lo-1].height)<
           (int64_t)g->lines[lo].y-y?lo-1:lo;
}
static uint32_t cluster_at(const amdt_bidi_geometry *g,uint32_t line,int64_t x,int nearest)
{
    const amdt_bidi_visual_line *l=&g->lines[line];
    uint32_t i,last=AMDT_NONE;
    for(i=l->first_cluster;i<l->first_cluster+l->cluster_count;i++) {
        const amdt_bidi_visual_cluster *c=&g->clusters[i];
        if(!c->width) continue;
        if(x<(int64_t)c->x+c->width) return (nearest || x>=c->x)?i:AMDT_NONE;
        last=i;
    }
    return nearest?last:AMDT_NONE;
}
amdt_status amdt_bidi_geometry_caret_at(const amdt_bidi_geometry *g,int64_t x,int64_t y,
                                        amdt_bidi_visual_position *out)
{
    uint32_t l,i;
    amdt_bidi_visual_position pos;
    if(!g || !out) return AMDT_INVALID_ARGUMENT;
    l=line_at(g,y,1); if(l==AMDT_NONE) return AMDT_INVALID_ARGUMENT;
    i=cluster_at(g,l,x,1);
    if(i==AMDT_NONE) {
        pos.stop=g->lines[l].first_stop;
        pos.affinity=prefer(&g->stops[pos.stop],AMDT_DISPLAY_AFTER);
    } else {
        const amdt_bidi_visual_cluster *c=&g->clusters[i];
        int right=x>=(int64_t)c->x+c->width || (x>=c->x &&
                   (uint64_t)(x-c->x)*2u>=c->width);
        pos.stop=right?c->right_stop:c->left_stop;
        pos.affinity=(right!=(c->level&1))?AMDT_DISPLAY_BEFORE:AMDT_DISPLAY_AFTER;
    }
    *out=pos; return AMDT_OK;
}
uint32_t amdt_bidi_geometry_link_at(const amdt_bidi_geometry *g,int64_t x,int64_t y)
{
    uint32_t l,i;
    if(!g) return AMDT_NONE;
    l=line_at(g,y,0); if(l==AMDT_NONE) return AMDT_NONE;
    i=cluster_at(g,l,x,0); return i==AMDT_NONE?AMDT_NONE:g->clusters[i].link;
}
amdt_status amdt_bidi_geometry_step(const amdt_bidi_geometry *g,amdt_bidi_visual_position from,
                                    int step,amdt_bidi_visual_position *out)
{
    amdt_bidi_visual_position pos;
    if(!out || !position_valid(g,from) || (step!=1 && step!=-1) ||
       (step<0 && !from.stop) || (step>0 && from.stop+1>=g->stop_count)) return AMDT_INVALID_ARGUMENT;
    pos.stop=step>0?from.stop+1:from.stop-1;
    pos.affinity=prefer(&g->stops[pos.stop],step>0?AMDT_DISPLAY_AFTER:AMDT_DISPLAY_BEFORE);
    *out=pos; return AMDT_OK;
}
uint32_t amdt_bidi_geometry_find(const amdt_bidi_geometry *g,uint32_t offset,
                                 amdt_display_affinity affinity,uint32_t first)
{
    uint32_t i;
    if(!g || !mask(affinity)) return AMDT_NONE;
    for(i=first;i<g->stop_count;i++) if(g->stops[i].offset==offset && (g->stops[i].affinities&mask(affinity)))
        return i;
    return AMDT_NONE;
}
amdt_status amdt_bidi_geometry_semantic(const amdt_bidi_geometry *g,amdt_bidi_visual_position pos,
                                        amdt_caret *out)
{
    if(!out || !position_valid(g,pos)) return AMDT_INVALID_ARGUMENT;
    return amdt_display_to_semantic(g->display,g->stops[pos.stop].offset,pos.affinity,out);
}
amdt_status amdt_bidi_geometry_range(const amdt_bidi_geometry *g,amdt_bidi_visual_position a,
                                     amdt_bidi_visual_position b,amdt_bidi_display_range *out)
{
    uint32_t x,y;
    if(!out || !position_valid(g,a) || !position_valid(g,b)) return AMDT_INVALID_ARGUMENT;
    x=g->stops[a.stop].offset; y=g->stops[b.stop].offset;
    out->start=x<y?x:y; out->end=x<y?y:x; return AMDT_OK;
}
amdt_status amdt_bidi_geometry_selection(const amdt_bidi_geometry *g,amdt_bidi_visual_position a,
                                         amdt_bidi_visual_position b,amdt_selection *out)
{
    amdt_bidi_display_range range;
    amdt_status status;
    if(!out) return AMDT_INVALID_ARGUMENT;
    status=amdt_bidi_geometry_range(g,a,b,&range);
    if(status!=AMDT_OK) return status;
    return amdt_display_selection(g->display,range.start,range.end,out);
}
static uint32_t rectangles(const amdt_bidi_geometry *g,amdt_bidi_display_range range,
                            amdt_bidi_selection_rect *out)
{
    amdt_bidi_selection_rect r={0};
    uint32_t i,count=0;
    if(range.start==range.end) return 0;
    for(i=0;i<g->cluster_count;i++) {
        const amdt_bidi_visual_cluster *c=&g->clusters[i];
        const amdt_bidi_visual_line *l=&g->lines[c->line];
        if(!c->width || c->offset>=range.end || c->offset+c->length<=range.start) continue;
        if(r.width && r.line==c->line && r.x+r.width==c->x) r.width+=c->width;
        else {
            if(r.width) { if(out) out[count]=r; count++; }
            r=(amdt_bidi_selection_rect){c->x,l->y,c->width,l->height,c->line};
        }
    }
    if(r.width) { if(out) out[count]=r; count++; }
    return count;
}
amdt_status amdt_bidi_geometry_rects(const amdt_bidi_geometry *g,amdt_bidi_display_range range,
                                     amdt_bidi_selection_rect *rects,uint32_t capacity,uint32_t *count)
{
    amdt_selection s;
    uint32_t n;
    amdt_status status;
    if(!g || !count || range.start>range.end || range.end>g->length) return AMDT_INVALID_ARGUMENT;
    if(g->length) {
        status=amdt_display_selection(g->display,range.start,range.end,&s);
        if(status!=AMDT_OK) return status;
    }
    n=rectangles(g,range,NULL);
    *count=n;
    if(!rects) return AMDT_OK;
    if(capacity<n) return AMDT_LIMIT;
    rectangles(g,range,rects); return AMDT_OK;
}
