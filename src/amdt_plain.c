#include "amdt_plain.h"
#include "amdt_pool.h"
#include "amdt_textrows.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Fragments of layouts that stay for the next use, besides those just used. */
#define KEEP 256u
/* Bytes that wait for the next layout while a page is shown. */
#define SPARE 8192u

typedef struct {
    uint32_t node, y, height, used;
    uint32_t right;       /* its widest line; the content of the page begins at 0 */
    uint32_t first, last; /* the blocks of its first and last line, or AMDT_NONE */
    int free;             /* the same at any width that has room for `right` */
    amdt_layout *layout; /* NULL: made again when needed */
} block;

typedef struct {
    const amdt_document *doc;
    const amdt_plain_options *opt;
    amdt_layout_options layout;
    block *blocks;
    uint32_t count, width, height;
    uint32_t margin, digit, line; /* line: the height of one of text */
    uint32_t inset, bleed;        /* of a code block: beside and above its text */
    uint32_t leading;             /* rows between lines of text */
    uint32_t kept, clock;
    amdt_pool pool;               /* of the layouts */
    const amdt_pictures *pictures;
} page;

/* ---- measuring ---- */

static unsigned face_of(amdt_style s)
{
    static const unsigned char text[4] = { AMDT_FACE_BODY, AMDT_FACE_ITALIC, AMDT_FACE_BOLD, AMDT_FACE_BOLD_ITALIC };
    if (s.heading_level) return s.heading_level > 2 ? AMDT_FACE_HEADING3 : AMDT_FACE_HEADING1 + s.heading_level - 1;
    if (s.flags & (AMDT_STYLE_CODE | AMDT_STYLE_LITERAL_HTML))
        return s.flags & AMDT_STYLE_STRONG ? AMDT_FACE_MONO_BOLD : AMDT_FACE_MONO;
    return text[((s.flags & (AMDT_STYLE_EMPHASIS | AMDT_STYLE_IMAGE_ALT)) != 0) |
                (s.flags & AMDT_STYLE_STRONG ? 2 : 0)];
}

static uint32_t unit(const amdt_plain_face *face, const char *s, size_t n, size_t *used)
{
    char bytes[4];
    size_t count, i;
    uint32_t advance = 0;
    if ((unsigned char)*s >= 0x20 && (unsigned char)*s < 0x7f) { *used = 1; return face->advance[(unsigned char)*s]; }
    *used = amdt_text_unit(s, n, bytes, &count);
    for (i = 0; i < count; ++i) advance += face->advance[(unsigned char)bytes[i]];
    return advance;
}

static uint32_t text_width(const amdt_plain_face *face, const char *s, size_t n)
{
    uint32_t advance = 0;
    size_t i, used;
    for (i = 0; i < n; i += used) advance += unit(face, s + i, n - i, &used);
    return advance;
}

static int measure(void *context, const char *s, size_t n, amdt_style style, amdt_metrics *m)
{
    const page *p = context;
    const amdt_plain_face *face = p->opt->face[face_of(style)];
    m->advance = unit(face, s, n, &m->bytes);
    m->ascent = face->ascent; m->descent = face->descent + p->leading;
    return 1;
}

static int span(void *context, const char *s, size_t n, amdt_style style, amdt_metrics *m)
{
    const page *p = context;
    const amdt_plain_face *face = p->opt->face[face_of(style)];
    m->bytes = n; m->advance = text_width(face, s, n);
    m->ascent = face->ascent; m->descent = face->descent + p->leading;
    return 1;
}

static int fit(void *context, uint32_t image, uint32_t room, uint32_t *width, uint32_t *height)
{ return amdt_picture_fit(context, image, room, width, height); }

/* ---- the document's structure ---- */

static const amdt_node *node_of(const page *p, uint32_t id) { return amdt_get_node(p->doc, id); }
static int is_list(const amdt_node *n) { return n->kind == AMDT_UNORDERED_LIST || n->kind == AMDT_ORDERED_LIST; }

static int inside(const page *p, uint32_t id, uint32_t ancestor)
{
    while (id != AMDT_NONE && id > ancestor) id = node_of(p, id)->parent;
    return id == ancestor;
}

/* Do two blocks belong to one tight list, nested tight lists included? */
static int tight(const amdt_document *doc, uint32_t a, uint32_t b)
{
    uint32_t top[2], id[2], k;
    id[0] = a; id[1] = b;
    for (k = 0; k < 2; ++k) {
        uint32_t n, nearest = AMDT_NONE;
        top[k] = AMDT_NONE;
        for (n = id[k]; n != AMDT_NONE; n = amdt_get_node(doc, n)->parent)
            if (is_list(amdt_get_node(doc, n))) { if (nearest == AMDT_NONE) nearest = n; top[k] = n; }
        if (nearest == AMDT_NONE || !amdt_get_node(doc, nearest)->tight) return 0;
    }
    return top[0] == top[1];
}

static uint32_t gap(void *context, const amdt_document *doc, uint32_t previous, uint32_t next)
{
    const page *p = context;
    const amdt_node *a = amdt_get_node(doc, previous), *b = amdt_get_node(doc, next);
    uint32_t space;
    if (b->kind == AMDT_HEADING) space = b->heading_level > 2 ? p->line : p->line * 5 / 4;
    else if (a->kind == AMDT_HEADING) space = p->line / 2;
    else space = tight(doc, previous, next) ? p->line / 5 : p->line * 2 / 3;
    return space + (a->kind == AMDT_CODE_BLOCK ? p->bleed : 0) + (b->kind == AMDT_CODE_BLOCK ? p->bleed : 0);
}

/* ---- the page ---- */

static void drop(page *p, block *b)
{
    if (!b->layout) return;
    p->kept -= amdt_layout_fragment_count(b->layout);
    amdt_layout_free(b->layout); b->layout = NULL;
}

static void keep(page *p, block *b, amdt_layout *layout)
{
    uint32_t i;
    amdt_layout_trim(layout);
    b->layout = layout; p->kept += amdt_layout_fragment_count(layout);
    /* What this and the last operation used stays, however much it is. */
    while (p->kept > KEEP) {
        block *oldest = NULL;
        for (i = 0; i < p->count; ++i)
            if (p->blocks[i].layout && &p->blocks[i] != b && p->blocks[i].used + 1 < p->clock &&
                (!oldest || p->blocks[i].used < oldest->used)) oldest = &p->blocks[i];
        if (!oldest) return;
        drop(p, oldest);
    }
}

/* Valid until the next call for another block. */
static amdt_status layout_of(page *p, uint32_t i, const amdt_layout **out)
{
    block *b = &p->blocks[i];
    b->used = p->clock;
    if (!b->layout) {
        amdt_layout *layout;
        amdt_layout_options o = p->layout;
        amdt_status s;
        o.cancel = NULL;
        s = amdt_layout_build_subtree(p->doc, b->node, &o, &layout);
        if (s != AMDT_OK) return s;
        keep(p, b, layout);
        if (p->pool.bytes > SPARE) amdt_pool_trim(&p->pool);
    }
    *out = b->layout;
    return AMDT_OK;
}

static void page_free(void *page_)
{
    page *p = page_;
    uint32_t i;
    if (!p) return;
    for (i = 0; i < p->count; ++i) amdt_layout_free(p->blocks[i].layout);
    amdt_pool_trim(&p->pool);
    free(p->blocks); free(p);
}

static uint32_t shift_of(const page *p, const amdt_line *line)
{ return node_of(p, line->block)->kind == AMDT_CODE_BLOCK ? p->inset : 0; }

static amdt_status page_build(void *context, const amdt_document *doc, uint32_t width, const void *previous, void **out)
{
    const amdt_plain_options *opt = context;
    const amdt_plain_face *body;
    amdt_layout_options *o;
    amdt_status s = AMDT_OK;
    uint32_t id, n = 0, y, right = 0, last = AMDT_NONE;
    const page *before = previous;
    page *p;
    *out = NULL;
    for (id = 0; id < AMDT_FACES; ++id)
        if (!opt->face[id] || !(opt->face[id]->ascent + opt->face[id]->descent) || !opt->face[id]->advance[' '])
            return AMDT_INVALID_ARGUMENT;
    if (!(p = calloc(1, sizeof(*p)))) return AMDT_OUT_OF_MEMORY;
    p->doc = doc; p->opt = opt; p->pictures = opt->pictures;
    if (before && before->pictures != p->pictures) before = NULL;
    body = opt->face[AMDT_FACE_BODY];
    p->digit = body->advance['0'] ? body->advance['0'] : body->advance[' '];
    p->line = (uint32_t)body->ascent + body->descent;
    p->leading = p->line / 7;
    p->margin = p->line / 2 > p->digit ? p->line / 2 : p->digit;
    p->inset = p->digit; p->bleed = p->line / 3;
    o = &p->layout;
    amdt_layout_options_init(o);
    o->width = width > 2 * p->margin + 8 * p->digit ? width - 2 * p->margin : 8 * p->digit;
    o->indent = 3 * p->digit;
    o->table_padding = p->line / 3;
    o->min_ascent = body->ascent; o->min_descent = body->descent + p->leading;
    o->allocator = amdt_pool_allocator(&p->pool);
    o->merge = 1;
    o->measure = measure; o->span = span; o->measure_context = p;
    o->gap = gap; o->gap_context = p;
    if (p->pictures) { o->picture = fit; o->picture_context = (void *)p->pictures; }
    o->cancel = opt->cancel; o->cancel_context = opt->cancel_context;

    for (id = node_of(p, 0)->first_child; id != AMDT_NONE; id = node_of(p, id)->next_sibling) ++n;
    if (n && !(p->blocks = calloc(n, sizeof(*p->blocks)))) { free(p); return AMDT_OUT_OF_MEMORY; }
    y = p->margin;
    for (id = node_of(p, 0)->first_child; id != AMDT_NONE; id = node_of(p, id)->next_sibling) {
        amdt_layout *layout = NULL;
        block *b = &p->blocks[p->count++];
        const block *was = before && before->doc == doc && before->opt == opt ? &before->blocks[p->count - 1] : NULL;
        if (was && was->free && was->right <= o->width) {
            *b = *was; b->layout = NULL; b->used = 0;
            if (o->cancel && !(p->count & 15u) && o->cancel(o->cancel_context)) { s = AMDT_CANCELLED; break; }
        } else {
            uint32_t i, lines;
            s = amdt_layout_build_subtree(doc, id, o, &layout);
            if (s != AMDT_OK) break;
            lines = amdt_layout_line_count(layout);
            b->first = lines ? amdt_layout_line(layout, 0)->block : AMDT_NONE;
            b->last = lines ? amdt_layout_line(layout, lines - 1)->block : AMDT_NONE;
            b->node = id; b->height = amdt_layout_height(layout);
            b->free = amdt_layout_free_of_width(layout);
            for (i = 0; i < lines; ++i) {
                const amdt_line *line = amdt_layout_line(layout, i);
                uint32_t edge = line->x + line->width + 2 * shift_of(p, line);
                if (b->right < edge) b->right = edge;
            }
        }
        if (b->first != AMDT_NONE && last != AMDT_NONE) y += gap(p, doc, last, b->first);
        if (b->last != AMDT_NONE) last = b->last;
        if (right < b->right) right = b->right;
        b->y = y;
        if (b->height > o->max_extent - y) { amdt_layout_free(layout); s = AMDT_LIMIT; break; }
        y += b->height;
        if (layout && p->kept + amdt_layout_fragment_count(layout) <= KEEP) keep(p, b, layout);
        else amdt_layout_free(layout);
    }
    if (s != AMDT_OK) { page_free(p); return s; }
    p->width = right + 2 * p->margin; p->height = y + p->margin;
    amdt_pool_trim(&p->pool);
    *out = p;
    return AMDT_OK;
}

static uint32_t page_width(const void *page_) { return ((const page *)page_)->width; }
static uint32_t page_height(const void *page_) { return ((const page *)page_)->height; }

/* The last block that begins at or above y; 0 before the first. */
static uint32_t block_at(const page *p, uint32_t y)
{
    uint32_t lo = 0, hi = p->count;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        if (p->blocks[mid].y <= y) lo = mid + 1; else hi = mid;
    }
    return lo ? lo - 1 : 0;
}

static uint32_t bottom(const amdt_line *line) { return line->y + line->ascent + line->descent; }

/* The first line that ends below y, or the number of lines. */
static uint32_t line_below(const amdt_layout *layout, uint32_t y)
{
    uint32_t lo = 0, hi = amdt_layout_line_count(layout);
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        if (bottom(amdt_layout_line(layout, mid)) <= y) lo = mid + 1; else hi = mid;
    }
    return lo;
}

static int page_anchor(const void *page_, const amdt_navigation *nav, uint32_t *y)
{
    page *p = (page *)page_;
    const amdt_layout *layout;
    uint32_t lo = 0, hi = p->count, i;
    if (!nav || !y || nav->kind != AMDT_NAV_ANCHOR || nav->document != p->doc) return 0;
    if (!nav->anchor) { *y = 0; return 1; }
    if (!node_of(p, nav->anchor) || node_of(p, nav->anchor)->kind != AMDT_HEADING) return 0;
    while (lo < hi) { /* nodes are numbered in the order of the document */
        uint32_t mid = lo + (hi - lo) / 2;
        if (p->blocks[mid].node <= nav->anchor) lo = mid + 1; else hi = mid;
    }
    if (!lo--) return 0;
    ++p->clock;
    if (p->blocks[lo].node == nav->anchor) *y = p->blocks[lo].y;
    else {
        if (layout_of(p, lo, &layout) != AMDT_OK) return 0;
        for (i = 0; i < amdt_layout_line_count(layout) && amdt_layout_line(layout, i)->block != nav->anchor; ++i) {}
        if (i == amdt_layout_line_count(layout)) return 0;
        *y = p->blocks[lo].y + amdt_layout_line(layout, i)->y;
    }
    *y -= *y < p->margin ? *y : p->margin;
    return 1;
}

/* A soft break has no bytes in the document, but its two sides. */
static uint32_t end_of(const amdt_fragment *f)
{ return f->offset + (f->length || !f->flags ? f->length : 1); }

/* A picture takes the place of a text that can be of several nodes. */
static amdt_caret start_of(const amdt_fragment *f) { return (amdt_caret){ f->node, f->offset }; }
static amdt_caret finish_of(const page *p, const amdt_fragment *f)
{
    amdt_caret start, end = { f->node, end_of(f) };
    if (f->flags == AMDT_FRAGMENT_PICTURE) amdt_picture_range(p->doc, f->image, &start, &end);
    return end;
}

static const char *text_of(const page *p, const amdt_fragment *f)
{ return amdt_string(p->doc, node_of(p, f->node)->text).data + f->offset; }

/* ---- pointer ---- */

/* The sign that copies a block of code, in the corner of its background: its
 * place in the content, given the first line of the block. */
static uint32_t sign_size(const page *p) { return p->line * 3 / 4 < 8 ? 8 : p->line * 3 / 4; }
static uint32_t sign_x(const page *p) { return p->layout.width - sign_size(p) - p->inset / 2; }
static int has_sign(const page *p, const amdt_line *line, const amdt_line *before)
{
    return node_of(p, line->block)->kind == AMDT_CODE_BLOCK && !(before && before->block == line->block) &&
           line->x + 4 * sign_size(p) < p->layout.width;
}

static amdt_status page_action(const void *page_, uint32_t width, uint32_t height, int32_t x, int32_t y,
                               uint32_t scroll_x, uint32_t scroll_y, amdt_action *out)
{
    page *p = (page *)page_;
    const amdt_layout *layout;
    const amdt_line *line;
    uint32_t i, k, at_x, at_y;
    amdt_status s;
    *out = amdt_action_for_node(NULL, AMDT_NONE);
    if (x < 0 || y < 0 || (uint32_t)x >= width || (uint32_t)y >= height || !p->count) return AMDT_OK;
    at_x = (uint32_t)x + scroll_x; at_y = (uint32_t)y + scroll_y;
    i = block_at(p, at_y);
    if (at_x < p->margin || at_y < p->blocks[i].y || at_y >= p->blocks[i].y + p->blocks[i].height) return AMDT_OK;
    at_x -= p->margin; at_y -= p->blocks[i].y;
    ++p->clock;
    if ((s = layout_of(p, i, &layout)) != AMDT_OK) return s;
    k = line_below(layout, at_y);
    if (k == amdt_layout_line_count(layout) || (line = amdt_layout_line(layout, k))->y > at_y) return AMDT_OK;
    if (has_sign(p, line, k ? amdt_layout_line(layout, k - 1) : NULL) && at_x + 2 >= sign_x(p) && at_x < sign_x(p) + sign_size(p) + 2) {
        *out = amdt_action_for_node(p->doc, line->block); return AMDT_OK;
    }
    for (k = 0; k < line->fragment_count; ++k) {
        const amdt_fragment *f = amdt_layout_fragment(layout, line->first_fragment + k);
        if (f->link != AMDT_NONE && at_x >= f->x && at_x < f->x + f->advance) {
            *out = amdt_action_for_node(p->doc, f->link); break;
        }
    }
    return AMDT_OK;
}

static uint32_t distance(int64_t at, int64_t from, int64_t to) /* to is outside */
{ return at < from ? (uint32_t)(from - at) : at >= to ? (uint32_t)(at - to + 1) : 0; }

/* The nearest line with text of a block, and how far it is. */
static amdt_status nearest_line(page *p, uint32_t i, int64_t y, const amdt_line **out, uint32_t *far)
{
    const amdt_layout *layout;
    amdt_status s = layout_of(p, i, &layout);
    uint32_t k, d;
    *out = NULL;
    if (s != AMDT_OK) return s;
    for (k = 0; k < amdt_layout_line_count(layout); ++k) {
        const amdt_line *line = amdt_layout_line(layout, k);
        int64_t top = (int64_t)p->blocks[i].y + line->y;
        if (!line->fragment_count) continue;
        d = distance(y, top, top + line->ascent + line->descent);
        if (!*out || d < *far) { *out = line; *far = d; }
    }
    return AMDT_OK;
}

static amdt_caret caret_at(const page *p, const amdt_fragment *f, int64_t x)
{
    const amdt_plain_face *face = p->opt->face[face_of(f->style)];
    const char *s;
    uint32_t at = 0;
    size_t used;
    if (x <= f->x) return start_of(f);
    if (x >= (int64_t)f->x + f->advance) return finish_of(p, f);
    if (f->flags) return (x - f->x) * 2 < f->advance ? start_of(f) : finish_of(p, f);
    x -= f->x; s = text_of(p, f);
    while (at < f->length) {
        uint32_t advance = unit(face, s + at, f->length - at, &used);
        if (x * 2 < advance) break;
        x -= advance; at += (uint32_t)used;
        if (x < 0) break;
    }
    return (amdt_caret){ f->node, f->offset + at };
}

static int same(amdt_caret a, amdt_caret b) { return a.node == b.node && a.offset == b.offset; }

static amdt_page_position position(amdt_caret at, int end)
{ return (amdt_page_position){ at.node, { at.offset, end ? AMDT_DISPLAY_BEFORE : AMDT_DISPLAY_AFTER } }; }

static amdt_status page_caret(const void *page_, int32_t x, int32_t y, uint32_t scroll_x, uint32_t scroll_y,
                              amdt_page_position *out)
{
    page *p = (page *)page_;
    const amdt_line *line, *best = NULL;
    const amdt_fragment *f = NULL;
    const amdt_layout *layout;
    int64_t at_x = (int64_t)x + scroll_x - p->margin, at_y = (int64_t)y + scroll_y;
    uint32_t i, start, block_ = 0, far = 0, d;
    amdt_caret at;
    amdt_status s;
    if (!p->count) return AMDT_INVALID_ARGUMENT;
    ++p->clock;
    start = block_at(p, at_y < 0 ? 0 : at_y > (int64_t)p->height ? p->height : (uint32_t)at_y);
    /* That block or the nearest one with text above it, and the next below. */
    for (i = start + 1; i-- > 0;) {
        if ((s = nearest_line(p, i, at_y, &line, &d)) != AMDT_OK) return s;
        if (line) { best = line; far = d; block_ = i; break; }
    }
    for (i = start + 1; i < p->count && (!best || far); ++i) {
        if ((s = nearest_line(p, i, at_y, &line, &d)) != AMDT_OK) return s;
        if (!line) continue;
        if (!best || d < far) { best = line; far = d; block_ = i; }
        break;
    }
    if (!best) return AMDT_INVALID_ARGUMENT;
    /* Another block's layout was used: ask again. */
    if ((s = nearest_line(p, block_, at_y, &line, &d)) != AMDT_OK || (s = layout_of(p, block_, &layout)) != AMDT_OK) return s;
    at_x -= shift_of(p, line);
    for (i = 0; i < line->fragment_count; ++i) {
        const amdt_fragment *g = amdt_layout_fragment(layout, line->first_fragment + i);
        d = distance(at_x, g->x, (int64_t)g->x + g->advance);
        if (!f || d < far) { f = g; far = d; }
        if (!d) break;
    }
    at = caret_at(p, f, at_x);
    *out = position(at, same(at, finish_of(p, f)));
    return AMDT_OK;
}

static amdt_status page_selection(const void *page_, amdt_page_position a, amdt_page_position b, amdt_selection *out)
{
    return amdt_selection_init(((const page *)page_)->doc, (amdt_caret){ a.scope, a.position.stop },
                               (amdt_caret){ b.scope, b.position.stop }, out);
}

/* ---- caret and keyboard ----
 * A position is a node and an offset in its text. The order of the keys is
 * that of the document; in a table that is one cell after another. */

typedef struct {
    uint32_t block;
    const amdt_layout *layout;
    const amdt_line *line;
    const amdt_fragment *f;
} place;

static int after(amdt_caret at, amdt_caret than)
{ return at.node > than.node || (at.node == than.node && at.offset > than.offset); }

/* The block that holds a node. */
static uint32_t block_of(const page *p, uint32_t node)
{
    uint32_t lo = 0, hi = p->count;
    while (lo < hi) { /* nodes are numbered in the order of the document */
        uint32_t mid = lo + (hi - lo) / 2;
        if (p->blocks[mid].node <= node) lo = mid + 1; else hi = mid;
    }
    return lo ? lo - 1 : AMDT_NONE;
}

typedef enum { STARTS, ENDS, FIRST_AFTER, LAST_BEFORE } search;

/* The fragment of a block that has the position at or after its start, or
 * before or at its end; or the first after it, or the last before it. */
static amdt_status find(page *p, uint32_t block_, amdt_caret at, search what, place *out)
{
    uint32_t i, k;
    amdt_status s = layout_of(p, block_, &out->layout);
    out->block = block_; out->f = NULL; out->line = NULL;
    if (s != AMDT_OK) return s;
    for (i = 0; i < amdt_layout_line_count(out->layout); ++i) {
        const amdt_line *line = amdt_layout_line(out->layout, i);
        for (k = 0; k < line->fragment_count; ++k) {
            const amdt_fragment *f = amdt_layout_fragment(out->layout, line->first_fragment + k);
            amdt_caret start = start_of(f), end = finish_of(p, f);
            int good;
            switch (what) {
            case STARTS: good = !after(start, at) && after(end, at); break;
            case ENDS: good = after(at, start) && !after(at, end); break;
            case FIRST_AFTER: good = !after(at, start) && (!out->f || after(start_of(out->f), start)); break;
            default: good = !after(end, at) && (!out->f || after(end, finish_of(p, out->f))); break;
            }
            if (good) { out->f = f; out->line = line; if (what < FIRST_AFTER) return AMDT_OK; }
        }
    }
    return AMDT_OK;
}

static amdt_status where(page *p, amdt_page_position at, place *out)
{
    uint32_t b = at.scope < amdt_node_count(p->doc) ? block_of(p, at.scope) : AMDT_NONE;
    int early = at.position.affinity == AMDT_DISPLAY_AFTER;
    amdt_status s;
    if (b == AMDT_NONE) return AMDT_INVALID_ARGUMENT;
    ++p->clock;
    s = find(p, b, (amdt_caret){ at.scope, at.position.stop }, early ? STARTS : ENDS, out);
    if (s == AMDT_OK && !out->f) s = find(p, b, (amdt_caret){ at.scope, at.position.stop }, early ? ENDS : STARTS, out);
    return s != AMDT_OK ? s : out->f ? AMDT_OK : AMDT_INVALID_ARGUMENT;
}

/* The next or the former stop inside a fragment. Characters without a width go
 * with the one before them. */
static amdt_caret stop_in(const page *p, const amdt_fragment *f, uint32_t offset, int direction)
{
    const amdt_plain_face *face = p->opt->face[face_of(f->style)];
    uint32_t at = 0, stop = 0, next;
    const char *s;
    size_t used;
    if (f->flags) return direction > 0 ? finish_of(p, f) : start_of(f);
    s = text_of(p, f);
    while (at < f->length) { /* stop: where the character that is at `at` begins */
        next = at;
        do { (void)unit(face, s + next, f->length - next, &used); next += (uint32_t)used; }
        while (next < f->length && !unit(face, s + next, f->length - next, &used));
        if (direction > 0 ? f->offset + at >= offset : f->offset + next >= offset) {
            stop = direction > 0 ? next : at; break;
        }
        at = next;
        if (at == f->length) stop = at;
    }
    return (amdt_caret){ f->node, f->offset + stop };
}

static amdt_status page_semantic(const void *page_, amdt_page_position at, amdt_caret *out)
{
    (void)page_;
    *out = (amdt_caret){ at.scope, at.position.stop };
    return AMDT_OK;
}

static amdt_status page_find(const void *page_, amdt_caret caret, amdt_display_affinity affinity, amdt_page_position *out)
{
    place found;
    *out = (amdt_page_position){ caret.node, { caret.offset, affinity } };
    return where((page *)page_, *out, &found);
}

/* The first text of the blocks from `b` on, or the last of those up to it. */
static amdt_status end_from(page *p, uint32_t b, int direction, amdt_page_position *out)
{
    for (; b < p->count; b += (uint32_t)direction) {
        place found;
        amdt_status s = direction > 0 ? find(p, b, (amdt_caret){ 0, 0 }, FIRST_AFTER, &found) :
                                        find(p, b, (amdt_caret){ UINT32_MAX, UINT32_MAX }, LAST_BEFORE, &found);
        if (s != AMDT_OK) return s;
        if (!found.f) continue;
        *out = position(direction > 0 ? start_of(found.f) : finish_of(p, found.f), direction < 0);
        return AMDT_OK;
    }
    return AMDT_INVALID_ARGUMENT;
}

static amdt_status page_edge(const void *page_, int end, amdt_page_position *out)
{
    page *p = (page *)page_;
    ++p->clock;
    return p->count ? end_from(p, end ? p->count - 1 : 0, end ? -1 : 1, out) : AMDT_INVALID_ARGUMENT;
}

static amdt_status page_step(const void *page_, amdt_page_position from, int direction, amdt_page_position *out)
{
    page *p = (page *)page_;
    amdt_caret at = { from.scope, from.position.stop };
    uint32_t b;
    place in, side, next;
    amdt_status s;
    if ((direction != 1 && direction != -1) || (s = where(p, from, &in)) != AMDT_OK) return AMDT_INVALID_ARGUMENT;
    b = in.block;
    if ((s = find(p, b, at, direction > 0 ? STARTS : ENDS, &in)) != AMDT_OK) return s;
    if (in.f) { *out = position(stop_in(p, in.f, at.offset, direction), direction > 0); return AMDT_OK; }
    if ((s = find(p, b, at, direction > 0 ? ENDS : STARTS, &side)) != AMDT_OK ||
        (s = find(p, b, at, direction > 0 ? FIRST_AFTER : LAST_BEFORE, &next)) != AMDT_OK) return s;
    if (!next.f) return end_from(p, b + (uint32_t)direction, direction, out);
    /* The other side of a change of style is the same place on the screen. */
    if (side.f && side.line == next.line && side.f->cell == next.f->cell &&
        (direction > 0 ? side.f->x + side.f->advance == next.f->x : next.f->x + next.f->advance == side.f->x))
        *out = position(stop_in(p, next.f, direction > 0 ? next.f->offset : end_of(next.f), direction), direction > 0);
    else *out = position(direction > 0 ? start_of(next.f) : finish_of(p, next.f), direction < 0);
    return AMDT_OK;
}

static uint32_t x_in(const page *p, const place *at, amdt_caret c)
{
    const amdt_fragment *f = at->f;
    uint32_t x = p->margin + shift_of(p, at->line) + f->x;
    if (!after(finish_of(p, f), c)) return x + f->advance;
    return f->flags || !after(c, start_of(f)) ? x :
           x + text_width(p->opt->face[face_of(f->style)], text_of(p, f), c.offset - f->offset);
}

static amdt_status page_rect(const void *page_, amdt_page_position at, amdt_page_rect *out)
{
    page *p = (page *)page_;
    place in;
    amdt_status s = where(p, at, &in);
    if (s != AMDT_OK) return s;
    *out = (amdt_page_rect){ x_in(p, &in, (amdt_caret){ at.scope, at.position.stop }), p->blocks[in.block].y + in.line->y, 1, in.line->ascent + in.line->descent };
    return AMDT_OK;
}

static amdt_status page_point(const void *page_, amdt_page_position at, uint32_t *x, uint32_t *y)
{
    amdt_page_rect r;
    amdt_status s = page_rect(page_, at, &r);
    if (s == AMDT_OK) { *x = r.x * 64u; *y = r.y * 64u; }
    return s;
}

/* The cell of a table row that is nearest to x, by the band's own row. */
static uint32_t cell_near(const amdt_layout *layout, uint32_t row, int64_t x)
{
    uint32_t i, best = AMDT_NONE, far = 0;
    for (i = 0; i < amdt_layout_cell_count(layout); ++i) {
        const amdt_cell_box *c = amdt_layout_cell(layout, i);
        uint32_t d = distance(x, c->x, (int64_t)c->x + c->width);
        if (c->row == row && (best == AMDT_NONE || d < far)) { best = i; far = d; }
    }
    return best;
}

static amdt_status page_vertical(const void *page_, amdt_page_position from, int direction, uint32_t preferred,
                                 amdt_page_position *out)
{
    page *p = (page *)page_;
    place in;
    uint32_t b, i, k;
    int64_t x = (int64_t)(preferred / 64u) - p->margin;
    amdt_status s = where(p, from, &in);
    if (s != AMDT_OK) return s;
    b = in.block;
    for (i = 0; amdt_layout_line(in.layout, i) != in.line; ++i) {}
    for (;;) {
        const amdt_layout *layout;
        const amdt_fragment *best = NULL;
        const amdt_line *line;
        uint32_t cell = AMDT_NONE, far = 0;
        amdt_caret c;
        int64_t at;
        if ((s = layout_of(p, b, &layout)) != AMDT_OK) return s;
        i += (uint32_t)direction;
        while (i >= amdt_layout_line_count(layout)) { /* also below 0 */
            b += (uint32_t)direction;
            if (b >= p->count) return AMDT_INVALID_ARGUMENT;
            if ((s = layout_of(p, b, &layout)) != AMDT_OK) return s;
            i = direction > 0 ? 0 : amdt_layout_line_count(layout) - 1;
        }
        line = amdt_layout_line(layout, i);
        at = x - shift_of(p, line);
        if (line->flags & AMDT_LINE_TABLE) cell = cell_near(layout, line->block, x);
        for (k = 0; k < line->fragment_count; ++k) {
            const amdt_fragment *f = amdt_layout_fragment(layout, line->first_fragment + k);
            uint32_t d = distance(at, f->x, (int64_t)f->x + f->advance);
            if (f->cell == cell && (!best || d < far)) { best = f; far = d; }
        }
        if (!best) continue;
        c = caret_at(p, best, at);
        *out = position(c, same(c, finish_of(p, best)));
        return AMDT_OK;
    }
}

static amdt_status page_target(const void *page_, uint32_t node, amdt_page_rect *out, uint32_t capacity, uint32_t *count)
{
    page *p = (page *)page_;
    const amdt_layout *layout;
    amdt_action action = amdt_action_for_node(p->doc, node);
    uint32_t b, i, k;
    amdt_status s;
    *count = 0;
    if (action.kind == AMDT_ACTION_NONE || (b = block_of(p, node)) == AMDT_NONE) return AMDT_OK;
    ++p->clock;
    if ((s = layout_of(p, b, &layout)) != AMDT_OK) return s;
    for (i = 0; i < amdt_layout_line_count(layout); ++i) {
        const amdt_line *line = amdt_layout_line(layout, i);
        uint32_t cell = AMDT_NONE, right = 0;
        amdt_page_rect r = { 0, p->blocks[b].y + line->y, 0, line->ascent + line->descent };
        if (action.kind == AMDT_ACTION_COPY_CODE) {
            if (line->block != node) continue;
            r.x = p->margin + line->x; r.width = p->layout.width - line->x;
            r.y -= r.y < p->bleed ? r.y : p->bleed; r.height += 2 * p->bleed;
            if (*count && capacity) out[0].height = r.y + r.height - out[0].y;
            else if (capacity) out[0] = r;
            *count = 1; continue;
        }
        for (k = 0; k < line->fragment_count; ++k) {
            const amdt_fragment *f = amdt_layout_fragment(layout, line->first_fragment + k);
            if (f->link != node || !f->advance) continue;
            if (r.width && f->cell == cell && f->x == right) {
                r.width += f->advance; right += f->advance;
                if (*count <= capacity) out[*count - 1].width = r.width;
                continue;
            }
            r.x = p->margin + f->x; r.width = f->advance; cell = f->cell; right = f->x + f->advance;
            if (*count < capacity) out[*count] = r;
            ++*count;
        }
    }
    return AMDT_OK;
}

static amdt_status page_button(const void *page_, uint32_t node, amdt_page_rect *out, uint32_t *count)
{
    page *p = (page *)page_;
    const amdt_layout *layout;
    uint32_t b = block_of(p, node), i;
    amdt_status s;
    *count = 0;
    if (b == AMDT_NONE) return AMDT_OK;
    ++p->clock;
    if ((s = layout_of(p, b, &layout)) != AMDT_OK) return s;
    for (i = 0; i < amdt_layout_line_count(layout); ++i) {
        const amdt_line *line = amdt_layout_line(layout, i);
        if (line->block != node) continue;
        if (has_sign(p, line, i ? amdt_layout_line(layout, i - 1) : NULL)) {
            *out = (amdt_page_rect){ p->margin + sign_x(p) - 2, p->blocks[b].y + line->y, sign_size(p) + 4, line->ascent + line->descent };
            *count = 1;
        }
        break;
    }
    return AMDT_OK;
}

static amdt_status page_next(const void *page_, uint32_t from, int direction, uint32_t top, uint32_t bottom_, uint32_t *out)
{
    page *p = (page *)page_;
    uint32_t nodes = (uint32_t)amdt_node_count(p->doc), id = from, k, i;
    int limited = !from;
    if (!p->count) return AMDT_INVALID_ARGUMENT;
    if (limited) {
        i = block_at(p, direction > 0 ? top : bottom_);
        id = direction > 0 ? p->blocks[i].node - 1 : i + 1 < p->count ? p->blocks[i + 1].node : nodes;
    }
    for (k = 0; k < 2 * nodes; ++k) {
        amdt_page_rect r[8];
        uint32_t n;
        amdt_status s;
        if (direction > 0) { if (++id >= nodes) { id = 0; limited = 0; continue; } }
        else if (id <= 1) { id = nodes; limited = 0; continue; }
        else --id;
        if (amdt_action_for_node(p->doc, id).kind == AMDT_ACTION_NONE) continue;
        if ((s = page_target(page_, id, r, 8, &n)) != AMDT_OK) return s;
        for (i = 0; i < n && i < 8; ++i)
            if (!limited || (direction > 0 ? r[i].y + r[i].height > top : r[i].y < bottom_)) { *out = id; return AMDT_OK; }
    }
    return AMDT_INVALID_ARGUMENT;
}

static amdt_status page_all(const void *page_, amdt_selection *out)
{
    amdt_status s = amdt_selection_all(((const page *)page_)->doc, out);
    return s == AMDT_OK && !out->document ? AMDT_INVALID_ARGUMENT : s;
}

amdt_status amdt_plain_rows(const void *page_, amdt_caret at, uint32_t *top, uint32_t *bottom_)
{
    page *p = (page *)page_;
    uint32_t side;
    *top = UINT32_MAX; *bottom_ = 0;
    for (side = 0; side < 2; ++side) {
        place in;
        uint32_t y, end;
        amdt_status s = where(p, position(at, (int)side), &in);
        if (s != AMDT_OK) return s;
        y = in.line->y; end = bottom(in.line);
        if (in.f->cell != AMDT_NONE) {
            const amdt_cell_box *c = amdt_layout_cell(in.layout, in.f->cell);
            y = c->y; end = c->y + c->height;
        }
        y += p->blocks[in.block].y; end += p->blocks[in.block].y;
        if (*top > y) *top = y;
        if (*bottom_ < end) *bottom_ = end;
    }
    return AMDT_OK;
}

static void no_context(void *context) { (void)context; }

const amdt_page_ops amdt_plain_ops = {
    .build = page_build, .free_page = page_free, .free_context = no_context, .width = page_width, .height = page_height,
    .anchor_scroll = page_anchor, .action_at = page_action, .caret_at = page_caret, .selection = page_selection,
    .semantic = page_semantic, .find_semantic = page_find, .edge = page_edge, .step = page_step, .caret_point = page_point,
    .vertical = page_vertical, .caret_rect = page_rect, .target = page_target, .next_target = page_next, .select_all = page_all,
    .button = page_button
};

/* ---- drawing ---- */

typedef struct {
    page *page;
    const amdt_plain_painter *to;
    int32_t dx, dy;             /* from the block to the host */
    uint32_t top, end, left, right; /* what is wanted, in the block */
    const amdt_selection *selection;
    /* Text not yet drawn: one call for all of one look, because on classic
     * hardware a call costs as much as thirty characters. */
    uint32_t x, next, count, baseline;
    unsigned face, colour, underline, strike;
    char bytes[256];
} painter;

static void fill(painter *d, uint32_t x, uint32_t y, uint32_t w, uint32_t h, unsigned colour)
{
    if (w && h) d->to->fill(d->to->context, (int32_t)x + d->dx, (int32_t)y + d->dy, w, h, colour);
}

static void frame(painter *d, uint32_t x, uint32_t y, uint32_t w, uint32_t h, unsigned colour)
{
    fill(d, x, y, w, 1, colour); fill(d, x, y + h - 1, w, 1, colour);
    fill(d, x, y, 1, h, colour); fill(d, x + w - 1, y, 1, h, colour);
}

static void flush(painter *d)
{
    const amdt_plain_face *face = d->page->opt->face[d->face];
    if (!d->count) return;
    d->to->text(d->to->context, (int32_t)d->x + d->dx, (int32_t)d->baseline + d->dy, d->bytes, d->count, d->face, d->colour);
    if (d->underline && face->descent > 1) fill(d, d->x, d->baseline + 1, d->next - d->x, 1, d->colour);
    if (d->strike) fill(d, d->x, d->baseline - face->ascent / 3, d->next - d->x, 1, d->colour);
    d->count = 0;
}

static void add_text(painter *d, uint32_t x, uint32_t baseline, const amdt_fragment *f, uint32_t from, uint32_t to, int marked)
{
    unsigned face = face_of(f->style), underline = f->link != AMDT_NONE, strike = (f->style.flags & AMDT_STYLE_STRIKE) != 0;
    unsigned colour = marked ? AMDT_COLOUR_MARK_TEXT : underline ? AMDT_COLOUR_LINK :
                      f->style.heading_level ? AMDT_COLOUR_HEADING : AMDT_COLOUR_TEXT;
    const amdt_plain_face *metrics = d->page->opt->face[face];
    const char *s = f->flags ? " " : text_of(d->page, f) - f->offset;
    if (f->flags) { from = 0; to = 1; }
    if (d->count && (d->face != face || d->colour != colour || d->underline != underline || d->strike != strike ||
                     d->next != x || d->baseline != baseline)) flush(d);
    while (from < to) {
        size_t count, used, i;
        if (d->count + 4 > sizeof(d->bytes)) flush(d);
        if (!d->count) {
            d->x = d->next = x; d->baseline = baseline;
            d->face = face; d->colour = colour; d->underline = underline; d->strike = strike;
        }
        used = amdt_text_unit(s + from, to - from, d->bytes + d->count, &count);
        for (i = 0; i < count; ++i) x += metrics->advance[(unsigned char)d->bytes[d->count++]];
        d->next = x; from += (uint32_t)used;
    }
}

/* One look of a fragment: its background and its text. */
static uint32_t piece(painter *d, const amdt_line *line, const amdt_fragment *f, uint32_t x, uint32_t from, uint32_t to, int marked)
{
    page *p = d->page;
    uint32_t w, baseline = line->y + line->ascent;
    if (from == f->offset && to == end_of(f)) w = f->advance;
    else w = text_width(p->opt->face[face_of(f->style)], text_of(p, f) + from - f->offset, to - from);
    if (marked) fill(d, x, line->y, w, line->ascent + line->descent, AMDT_COLOUR_MARK);
    else if ((f->style.flags & AMDT_STYLE_CODE) && node_of(p, line->block)->kind != AMDT_CODE_BLOCK)
        fill(d, x, baseline - f->ascent, w, f->ascent + f->descent, AMDT_COLOUR_CODE_BACK);
    if (!(f->flags & AMDT_FRAGMENT_TAB)) add_text(d, x, baseline, f, from, to, marked);
    return x + w;
}

static void paint_fragment(painter *d, const amdt_line *line, const amdt_fragment *f, uint32_t x)
{
    uint32_t from = f->offset, to = end_of(f), a = to, b = to;
    const amdt_selection *s = d->selection;
    if (x >= d->right || x + f->advance <= d->left) return;
    if (f->flags == AMDT_FRAGMENT_PICTURE) {
        flush(d);
        d->to->picture(d->to->context, f->image, (int32_t)x + d->dx, (int32_t)(line->y + line->ascent - f->ascent) + d->dy,
                       f->advance, f->ascent, s && after(finish_of(d->page, f), s->start) && after(s->end, start_of(f)));
        return;
    }
    if (s && amdt_selection_intersects(s, f->node, from, to)) {
        a = s->start.node == f->node && s->start.offset > from ? s->start.offset : from;
        if (s->end.node == f->node && s->end.offset < to) b = s->end.offset;
        if (f->flags) { a = from; b = to; }
    }
    if (a > from) x = piece(d, line, f, x, from, a, 0);
    if (b > a) x = piece(d, line, f, x, a, b, 1);
    if (to > b) (void)piece(d, line, f, x, b, to, 0);
}

static void paint_marker(painter *d, const amdt_line *line, uint32_t edge)
{
    page *p = d->page;
    const amdt_plain_face *body = p->opt->face[AMDT_FACE_BODY];
    const amdt_node *item = node_of(p, line->item);
    uint32_t baseline = line->y + line->ascent, size, x, y, w = 0;
    char text[16];
    int i, n;
    edge -= edge < p->digit / 2 + 1 ? edge : p->digit / 2 + 1;
    if (item->task != AMDT_NOT_TASK) {
        size = body->ascent * 3 / 4; if (size < 5) size = 5;
        x = edge > size ? edge - size : 0; y = baseline - size;
        frame(d, x, y, size, size, AMDT_COLOUR_TEXT);
        if (item->task == AMDT_TASK_CHECKED) fill(d, x + 2, y + 2, size - 4, size - 4, AMDT_COLOUR_TEXT);
        return;
    }
    if (node_of(p, item->parent)->kind != AMDT_ORDERED_LIST) {
        size = (body->ascent + 1) / 3; if (size < 2) size = 2;
        x = edge > size + p->digit / 2 ? edge - size - p->digit / 2 : 0;
        fill(d, x, baseline - body->ascent * 3 / 8 - size / 2, size, size, AMDT_COLOUR_TEXT);
        return;
    }
    n = snprintf(text, sizeof(text), "%lu%c", (unsigned long)line->ordinal, node_of(p, item->parent)->marker == ')' ? ')' : '.');
    for (i = 0; i < n; ++i) w += body->advance[(unsigned char)text[i]];
    /* A long number goes into the margin. */
    d->to->text(d->to->context, (int32_t)edge - (int32_t)w + d->dx, (int32_t)baseline + d->dy, text, (uint32_t)n,
                AMDT_FACE_BODY, AMDT_COLOUR_TEXT);
}

/* The bars of the quotes a line is in, joined to those of the line before, and
 * the marker of its list item. */
static void paint_prefix(painter *d, const amdt_line *before, const amdt_line *line)
{
    page *p = d->page;
    uint32_t id, level = 0, at = 0;
    if (!line->quote_depth && line->item == AMDT_NONE) return;
    for (id = line->block; id != AMDT_NONE; id = node_of(p, id)->parent)
        level += node_of(p, id)->kind == AMDT_QUOTE || is_list(node_of(p, id));
    for (id = line->block; id != AMDT_NONE; id = node_of(p, id)->parent) {
        const amdt_node *n = node_of(p, id);
        if (id == line->item) at = level;
        if (n->kind != AMDT_QUOTE && !is_list(n)) continue;
        --level;
        if (n->kind == AMDT_QUOTE) {
            uint32_t y = before && inside(p, before->block, id) ? bottom(before) : line->y, x = level * p->layout.indent + p->digit / 2;
            if (x + 3 <= line->x) fill(d, x, y, p->digit > 6 ? 3 : 2, bottom(line) - y, AMDT_COLOUR_LINE);
        }
    }
    if (at && at * p->layout.indent <= line->x) paint_marker(d, line, at * p->layout.indent);
}

static void paint_cells(painter *d, const amdt_layout *layout)
{
    uint32_t lo = 0, hi = amdt_layout_cell_count(layout), n = hi, i;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        const amdt_cell_box *c = amdt_layout_cell(layout, mid);
        if (c->y + c->height < d->top) lo = mid + 1; else hi = mid;
    }
    while (lo && lo < n && amdt_layout_cell(layout, lo)->column) --lo; /* the row's first */
    for (i = lo; i < n; ++i) {
        const amdt_cell_box *c = amdt_layout_cell(layout, i), *last = c;
        uint32_t k = i;
        if (c->y >= d->end) break;
        while (k + 1 < n && amdt_layout_cell(layout, k + 1)->column) last = amdt_layout_cell(layout, ++k);
        if (c->flags & AMDT_CELL_HEADER) fill(d, c->x, c->y, last->x + last->width - c->x, c->height, AMDT_COLOUR_HEAD_BACK);
        fill(d, c->x, c->y, last->x + last->width - c->x + 1, 1, AMDT_COLOUR_LINE);
        fill(d, c->x, c->y + c->height, last->x + last->width - c->x + 1, 1, AMDT_COLOUR_LINE);
        for (; i < k; ++i) { c = amdt_layout_cell(layout, i); fill(d, c->x, c->y, 1, c->height, AMDT_COLOUR_LINE); }
        fill(d, last->x, last->y, 1, last->height, AMDT_COLOUR_LINE);
        fill(d, last->x + last->width, last->y, 1, last->height, AMDT_COLOUR_LINE);
    }
}

/* Two sheets, one over the other. */
static void paint_sign(painter *d, uint32_t y)
{
    uint32_t size = sign_size(d->page), x = sign_x(d->page), off = size / 4, sheet = size - off;
    fill(d, x - 2, y, size + 4, size, AMDT_COLOUR_CODE_BACK); /* long code goes under it */
    frame(d, x + off, y, sheet, sheet, AMDT_COLOUR_LINK);
    fill(d, x, y + off, sheet, sheet, AMDT_COLOUR_CODE_BACK);
    frame(d, x, y + off, sheet, sheet, AMDT_COLOUR_LINK);
}

/* The text in the place of a picture, in a frame. Returns what follows it. */
static uint32_t paint_alternative(painter *d, const amdt_layout *layout, const amdt_line *line, uint32_t k)
{
    const amdt_fragment *f = amdt_layout_fragment(layout, line->first_fragment + k), *g = f, *next;
    uint32_t ascent = f->ascent, height = line->ascent + line->descent;
    while (++k < line->fragment_count &&
           (next = amdt_layout_fragment(layout, line->first_fragment + k))->image == f->image && next->cell == f->cell) {
        g = next;
        if (ascent < g->ascent) ascent = g->ascent;
    }
    if (f->image == AMDT_NONE || f->flags == AMDT_FRAGMENT_PICTURE) return k;
    ascent = line->ascent - ascent;
    if (f->x < d->right + 2 && g->x + g->advance + 2 > d->left)
        frame(d, f->x > 1 ? f->x - 2 : 0, line->y + ascent, g->x + g->advance + 2 - (f->x > 1 ? f->x - 2 : 0), height - ascent, AMDT_COLOUR_LINE);
    return k;
}

static void paint_block(painter *d, const amdt_layout *layout)
{
    page *p = d->page;
    uint32_t i, k, n = amdt_layout_line_count(layout);
    paint_cells(d, layout);
    i = line_below(layout, d->top);
    if (i) --i; /* its background or bar can reach further */
    for (; i < n; ++i) {
        const amdt_line *line = amdt_layout_line(layout, i), *before = i ? amdt_layout_line(layout, i - 1) : NULL;
        amdt_kind kind = node_of(p, line->block)->kind;
        uint32_t shift = shift_of(p, line);
        if (before && bottom(before) >= d->end) break;
        if (kind == AMDT_CODE_BLOCK) {
            const amdt_line *after = i + 1 < n ? amdt_layout_line(layout, i + 1) : NULL;
            uint32_t up = before && before->block == line->block ? 0 : p->bleed;
            uint32_t down = after && after->block == line->block ? 0 : p->bleed;
            uint32_t w = p->width - 2 * p->margin > p->layout.width ? p->width - 2 * p->margin : p->layout.width;
            /* The first block can begin above the block's own top. */
            d->to->fill(d->to->context, (int32_t)line->x + d->dx, (int32_t)line->y - (int32_t)up + d->dy, w - line->x,
                        up + line->ascent + line->descent + down, AMDT_COLOUR_CODE_BACK);
        }
        paint_prefix(d, before, line);
        if (kind == AMDT_RULE)
            fill(d, line->x, line->y + (line->ascent + line->descent) / 2, p->layout.width - line->x, 1, AMDT_COLOUR_LINE);
        if (line->y >= d->end || bottom(line) <= d->top) continue;
        for (k = 0; k < line->fragment_count; ++k) {
            const amdt_fragment *f = amdt_layout_fragment(layout, line->first_fragment + k);
            paint_fragment(d, line, f, f->x + shift);
        }
        flush(d);
        for (k = 0; k < line->fragment_count;) k = paint_alternative(d, layout, line, k);
        if (has_sign(p, line, before)) paint_sign(d, line->y);
    }
}

/* An outline, so that it is also seen in what is selected. */
static amdt_status paint_focus(painter *d, uint32_t node, int32_t dx, int32_t dy)
{
    amdt_page_rect r[16];
    uint32_t i, n;
    amdt_status s;
    if (!node) return AMDT_OK;
    s = page_target(d->page, node, r, 16, &n);
    d->dx = dx - (int32_t)AMDT_PLAIN_OUTLINE; d->dy = dy - (int32_t)AMDT_PLAIN_OUTLINE;
    for (i = 0; s == AMDT_OK && i < n && i < 16; ++i) {
        uint32_t w = r[i].width + 2 * AMDT_PLAIN_OUTLINE, h = r[i].height + 2 * AMDT_PLAIN_OUTLINE;
        frame(d, r[i].x, r[i].y, w, h, AMDT_COLOUR_TEXT);
    }
    return s;
}

amdt_status amdt_plain_paint(const void *page_, const amdt_plain_painter *to, const amdt_page_rect *part,
                             int32_t dx, int32_t dy, const amdt_selection *selection, uint32_t focus)
{
    page *p = (page *)page_;
    painter d;
    uint32_t i;
    amdt_status s;
    if (!p || !to || !part || !part->width || !part->height) return AMDT_INVALID_ARGUMENT;
    d.page = p; d.to = to; d.selection = selection; d.count = 0;
    to->fill(to->context, (int32_t)part->x + dx, (int32_t)part->y + dy, part->width, part->height, AMDT_COLOUR_BACK);
    if (!p->count) return AMDT_OK;
    ++p->clock;
    d.left = part->x > p->margin ? part->x - p->margin : 0;
    d.right = part->x + part->width > p->margin ? part->x + part->width - p->margin : 0;
    d.dx = dx + (int32_t)p->margin;
    i = block_at(p, part->y);
    if (i) --i; /* the background of code reaches below its block */
    for (; i < p->count; ++i) {
        const block *b = &p->blocks[i];
        const amdt_layout *layout;
        if (b->y >= part->y + part->height + p->bleed) break;
        if (b->y + b->height + p->bleed < part->y) continue;
        if ((s = layout_of(p, i, &layout)) != AMDT_OK) return s;
        d.dy = dy + (int32_t)b->y;
        d.top = part->y > b->y ? part->y - b->y : 0;
        d.end = part->y + part->height > b->y ? part->y + part->height - b->y : 0;
        paint_block(&d, layout);
    }
    return paint_focus(&d, focus, dx, dy);
}
