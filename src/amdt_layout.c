#include "amdt_picture.h"

#include <stdlib.h>
#include <string.h>

#define DEPTH_LIMIT 128u
#if defined(__GNUC__)
#define APART __attribute__((noinline)) /* its variables are not part of every level's */
#else
#define APART
#endif

struct amdt_layout {
    amdt_allocator alloc;
    const amdt_document *doc;
    amdt_line *lines;
    amdt_fragment *fragments;
    amdt_cell_box *cells;
    size_t cell_count, cell_cap;
    size_t line_count, fragment_count, line_cap, fragment_cap;
    uint32_t width, height;
    int squeezed;  /* see amdt_layout_free_of_width */
    uint32_t word; /* the widest one, which is not to be divided if possible */
};

typedef struct {
    uint32_t item, ordinal;
    int used;
} marker;

typedef struct {
    amdt_style style;
    uint32_t link, image, indent, quotes;
    marker *mark;
} context;

typedef struct {
    const amdt_document *doc;
    amdt_layout *layout;
    amdt_layout_options opt;
    amdt_status error;
    uint32_t steps; /* see poll */
    amdt_fragment *word;
    size_t word_count, word_cap;
    uint64_t word_width;
    unsigned char *breaks;
    size_t break_cap;
    amdt_fragment gap;
    int has_gap, active, literal, literal_code;
    amdt_line line;
    context block_context;
    uint32_t right;
    int line_started;
} builder;

static void *a_alloc(void *ctx, size_t n) { (void)ctx; return malloc(n); }
static void *a_resize(void *ctx, void *p, size_t n) { (void)ctx; return realloc(p, n); }
static void a_release(void *ctx, void *p) { (void)ctx; free(p); }

void amdt_layout_options_init(amdt_layout_options *o)
{
    if (!o) return;
    memset(o, 0, sizeof(*o));
    o->width = 640;
    o->indent = 24;
    o->block_gap = 5;
    o->min_ascent = 10;
    o->min_descent = 3;
    o->max_lines = AMDT_UNLIMITED;
    o->max_fragments = AMDT_UNLIMITED;
    o->max_extent = 0x3fffffffu;
    o->table_padding = 4; o->max_table_columns = AMDT_UNLIMITED; o->max_table_cells = AMDT_UNLIMITED;
    o->tab_columns = AMDT_DEFAULT_TAB_COLUMNS;
}

void amdt_layout_free(amdt_layout *l)
{
    amdt_allocator a;
    if (!l) return;
    a = l->alloc;
    if (l->lines) a.release(a.context, l->lines);
    if (l->fragments) a.release(a.context, l->fragments);
    if (l->cells) a.release(a.context, l->cells);
    a.release(a.context, l);
}

int amdt_layout_free_of_width(const amdt_layout *l) { return l && !l->squeezed; }

static void *trim(amdt_allocator *a, void *p, size_t *cap, size_t count, size_t size)
{
    void *q;
    if (!p || *cap - count < 8 || !count || !(q = a->allocate(a->context, count * size))) return p;
    memcpy(q, p, count * size);
    a->release(a->context, p);
    *cap = count;
    return q;
}

void amdt_layout_trim(amdt_layout *l)
{
    if (!l) return;
    l->lines = trim(&l->alloc, l->lines, &l->line_cap, l->line_count, sizeof(*l->lines));
    l->fragments = trim(&l->alloc, l->fragments, &l->fragment_cap, l->fragment_count, sizeof(*l->fragments));
    l->cells = trim(&l->alloc, l->cells, &l->cell_cap, l->cell_count, sizeof(*l->cells));
}

const amdt_document *amdt_layout_document(const amdt_layout *l) { return l ? l->doc : NULL; }
uint32_t amdt_layout_line_count(const amdt_layout *l) { return l ? (uint32_t)l->line_count : 0; }
uint32_t amdt_layout_fragment_count(const amdt_layout *l) { return l ? (uint32_t)l->fragment_count : 0; }
uint32_t amdt_layout_cell_count(const amdt_layout *l) { return l ? (uint32_t)l->cell_count : 0; }
const amdt_cell_box *amdt_layout_cell(const amdt_layout *l, uint32_t i)
{ return l && i < l->cell_count ? &l->cells[i] : NULL; }
uint32_t amdt_layout_width(const amdt_layout *l) { return l ? l->width : 0; }
uint32_t amdt_layout_height(const amdt_layout *l) { return l ? l->height : 0; }
const amdt_line *amdt_layout_line(const amdt_layout *l, uint32_t i)
{ return l && i < l->line_count ? &l->lines[i] : NULL; }
const amdt_fragment *amdt_layout_fragment(const amdt_layout *l, uint32_t i)
{ return l && i < l->fragment_count ? &l->fragments[i] : NULL; }

uint32_t amdt_layout_hit(const amdt_layout *l, uint32_t x, uint32_t y)
{
    size_t lo = 0, hi, end;
    const amdt_line *line;
    if (!l) return AMDT_NONE;
    hi = l->line_count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (l->lines[mid].y <= y) lo = mid + 1;
        else hi = mid;
    }
    if (!lo) return AMDT_NONE;
    line = &l->lines[lo-1];
    if ((uint64_t)y >= (uint64_t)line->y + line->ascent + line->descent)
        return AMDT_NONE;
    lo = line->first_fragment;
    end = hi = lo + line->fragment_count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        const amdt_fragment *f = &l->fragments[mid];
        if ((uint64_t)f->x + f->advance <= x) lo = mid + 1;
        else hi = mid;
    }
    return lo < end && l->fragments[lo].x <= x && l->fragments[lo].advance
         ? (uint32_t)lo : AMDT_NONE;
}

static int fail(builder *b, amdt_status status)
{
    if (b->error == AMDT_OK) b->error = status;
    return 0;
}

/* Called for every unit of text. The question itself may be slow: on AROS it
 * takes longer than the work for a unit. So ask at the first step and then
 * only now and then. */
static int poll(builder *b)
{
    if (b->steps++ & 255u) return 1;
    return !(b->opt.cancel && b->opt.cancel(b->opt.cancel_context)) ||
           fail(b, AMDT_CANCELLED);
}

static int reserve(builder *b, void **p, size_t *cap, size_t need,
                   size_t limit, size_t elem)
{
    size_t n;
    void *mem;
    if (need > limit || need > SIZE_MAX / elem) return fail(b, AMDT_LIMIT);
    if (need <= *cap) return 1;
    n = *cap ? *cap : (limit < 16 ? limit : 16);
    while (n < need) {
        if (n > limit / 2) { n = limit; break; }
        n *= 2;
    }
    if (n > SIZE_MAX / elem) n = need;
    mem = *p ? b->layout->alloc.resize(b->layout->alloc.context, *p, n * elem)
             : b->layout->alloc.allocate(b->layout->alloc.context, n * elem);
    if (!mem) return fail(b, AMDT_OUT_OF_MEMORY);
    *p = mem; *cap = n;
    return 1;
}

static int add_coord(builder *b, uint32_t a, uint32_t c, uint32_t *out)
{
    if (a > b->opt.max_extent || c > b->opt.max_extent - a)
        return fail(b, AMDT_LIMIT);
    *out = a + c;
    return 1;
}

static uint32_t indent_more(builder *b, uint32_t indent)
{
    uint32_t limit = b->opt.width - 1;
    if (b->opt.indent > limit - indent) b->layout->squeezed = 1;
    return b->opt.indent > limit - indent ? limit : indent + b->opt.indent;
}

static void reset_line(builder *b, uint32_t block)
{
    memset(&b->line, 0, sizeof(b->line));
    b->line.block = block;
    b->line.x = b->block_context.indent;
    b->line.quote_depth = b->block_context.quotes;
    b->line.item = AMDT_NONE;
    b->line.first_fragment = (uint32_t)b->layout->fragment_count;
    b->line.ascent = b->opt.min_ascent;
    b->line.descent = b->opt.min_descent;
    b->right = b->line.x;
    b->line_started = 0;
}

static int finish_line(builder *b);

/* The width ends this line, not the text. */
static int wrap_line(builder *b)
{
    b->layout->squeezed = 1;
    return finish_line(b);
}

static int gap_before(builder *b, uint32_t block)
{
    amdt_layout *l = b->layout;
    if (!l->line_count) return 1;
    return add_coord(b, l->height, b->opt.gap ?
                     b->opt.gap(b->opt.gap_context, b->doc, l->lines[l->line_count-1].block, block) :
                     b->opt.block_gap, &l->height);
}

static APART int begin(builder *b, uint32_t block, context ctx, int literal)
{
    if (!gap_before(b, block)) return 0;
    b->active = 1; b->literal = literal; b->block_context = ctx;
    b->literal_code = amdt_get_node(b->doc,block)->kind==AMDT_CODE_BLOCK;
    reset_line(b, block);
    if (b->literal_code && b->opt.code_header_height) {
        uint32_t w=b->opt.width-b->line.x;
        if (w<b->opt.code_action_width) w=b->opt.code_action_width;
        if (!add_coord(b,b->line.x,w,&b->right)) return 0;
        b->line.flags|=AMDT_LINE_CODE_HEADER;
        b->layout->squeezed=1;
        b->line.ascent=b->opt.code_header_height;
        b->line.descent=0;
        b->line.action_width=b->opt.code_action_width;
        if (!finish_line(b)) return 0;
    }
    return 1;
}

static APART int finish_line(builder *b)
{
    amdt_layout *l = b->layout;
    marker *m = b->block_context.mark;
    uint32_t height, bottom;
    void *p = l->lines;
    if (!poll(b) ||
        !add_coord(b, b->line.ascent, b->line.descent, &height) ||
        !add_coord(b, l->height, height, &bottom) ||
        !reserve(b, &p, &l->line_cap, l->line_count+1, b->opt.max_lines, sizeof(amdt_line)))
        return 0;
    l->lines = p;
    b->line.y = l->height;
    b->line.width = b->right - b->line.x;
    b->line.fragment_count = (uint32_t)l->fragment_count - b->line.first_fragment;
    if (b->right > b->opt.width) b->line.flags |= AMDT_LINE_OVERFLOW;
    if (m && !m->used) {
        b->line.item = m->item; b->line.ordinal = m->ordinal; m->used = 1;
    }
    l->lines[l->line_count++] = b->line;
    l->height = bottom;
    if (l->width < b->right) l->width = b->right;
    reset_line(b, b->line.block);
    return 1;
}

/* With opt.span a space of one byte is a unit like the others. */
static int joins(const builder *b, const amdt_fragment *f)
{ return !f->flags || (b->opt.span && f->flags == AMDT_FRAGMENT_SPACE && f->length == 1); }

static int emit(builder *b, amdt_fragment f)
{
    amdt_layout *l = b->layout;
    void *p = l->fragments;
    uint32_t right;
    if (!poll(b) || !add_coord(b, b->right, f.advance, &right)) return 0;
    /* The fragment before has the same node, and so the same style and cell. */
    if (b->opt.merge && l->fragment_count > b->line.first_fragment) {
        amdt_fragment *o = &l->fragments[l->fragment_count-1];
        if (o->node == f.node && o->offset + o->length == f.offset && joins(b, o) && joins(b, &f) &&
            o->ascent == f.ascent && o->descent == f.descent) {
            o->flags = 0;
            o->length += f.length; o->advance += f.advance;
            b->right = right;
            return 1;
        }
    }
    if (!reserve(b, &p, &l->fragment_cap, l->fragment_count+1,
                 b->opt.max_fragments, sizeof(f))) return 0;
    l->fragments = p;
    f.x = b->right;
    l->fragments[l->fragment_count++] = f;
    b->right = right;
    if (b->line.ascent < f.ascent) b->line.ascent = f.ascent;
    if (b->line.descent < f.descent) b->line.descent = f.descent;
    b->line_started = 1;
    return 1;
}

/* How narrow a column can make it: a picture gives way. */
static uint32_t least(const amdt_fragment *f)
{
    return f->flags == AMDT_FRAGMENT_PICTURE && f->advance > AMDT_PICTURE_LEAST ? AMDT_PICTURE_LEAST : f->advance;
}

static APART int flush_word(builder *b)
{
    size_t i;
    uint32_t available = b->opt.width - b->line.x;
    uint64_t gap = b->line_started && b->has_gap ? b->gap.advance : 0;
    if (!b->word_count) return 1;
    if (b->word_count == 1 && b->word->flags == AMDT_FRAGMENT_PICTURE) {
        if (b->layout->word < least(b->word)) b->layout->word = least(b->word);
    } else if (b->layout->word < b->word_width)
        b->layout->word = b->word_width < b->opt.max_extent ? (uint32_t)b->word_width : b->opt.max_extent;
    if (b->line_started && (uint64_t)b->right + gap + b->word_width > b->opt.width) {
        if (!wrap_line(b)) return 0;
    } else if (b->line_started && b->has_gap && !emit(b, b->gap)) return 0;
    b->has_gap = 0;
    for (i = 0; i < b->word_count; ++i) {
        amdt_fragment f = b->word[i];
        /* Whole words move intact. Only an overlong word may split at the
         * provider's unit boundary. One overwide unit is emitted, not looped. */
        if (b->word_width > available && b->line_started &&
            (uint64_t)b->right + f.advance > b->opt.width && !wrap_line(b))
            return 0;
        if (!emit(b, f)) return 0;
    }
    b->word_count = 0; b->word_width = 0;
    return 1;
}

static APART int end_block(builder *b)
{
    if (!b->active) return 1;
    if (!flush_word(b)) return 0;
    /* A terminal newline in a literal block already closed its last line. */
    if ((b->line_started || !b->literal ||
         b->layout->line_count == 0 ||
         b->layout->lines[b->layout->line_count-1].block != b->line.block ||
         (b->layout->lines[b->layout->line_count-1].flags&AMDT_LINE_CODE_HEADER)) &&
        !finish_line(b)) return 0;
    b->active = 0; b->has_gap = 0;
    return 1;
}

static int measure_by(builder *b, amdt_measure_fn provider, uint32_t node, uint32_t off, const char *s,
                      size_t n, context ctx, unsigned flags, amdt_fragment *f,
                      size_t *consumed)
{
    amdt_metrics m = {0,0,0,0};
    if (!poll(b)) return 0;
    if (!n || !provider(b->opt.measure_context, s, n, ctx.style, &m) ||
        !m.bytes || m.bytes > n ||
        (m.bytes < n && ((unsigned char)s[m.bytes] & 0xc0u) == 0x80u))
        return fail(b, AMDT_INVALID_ARGUMENT);
    if (m.advance > b->opt.max_extent ||
        (uint64_t)m.ascent + m.descent > b->opt.max_extent)
        return fail(b, AMDT_LIMIT);
    memset(f, 0, sizeof(*f));
    f->node = node; f->offset = off; f->length = (uint32_t)m.bytes;
    f->advance = m.advance; f->ascent = m.ascent; f->descent = m.descent;
    f->style = ctx.style; f->link = ctx.link; f->image = ctx.image; f->flags = flags;
    f->cell = AMDT_NONE;
    *consumed = m.bytes;
    return 1;
}

static int measure(builder *b, uint32_t node, uint32_t off, const char *s,
                   size_t n, context ctx, unsigned flags, amdt_fragment *f,
                   size_t *consumed)
{ return measure_by(b, b->opt.measure, node, off, s, n, ctx, flags, f, consumed); }

/* The rest of a span in one piece, if it has room on a line. */
static int whole(builder *b, uint32_t node, uint32_t off, const char *s,
                 size_t n, context ctx, amdt_fragment *f, size_t *consumed)
{
    uint32_t from = b->literal && !b->literal_code ? b->right : b->line.x;
    if (!measure_by(b, b->opt.span, node, off, s, n, ctx, 0, f, consumed)) return 0;
    if (*consumed != n) return fail(b, AMDT_INVALID_ARGUMENT);
    if (!b->literal_code && (uint64_t)from + f->advance > b->opt.width) *consumed = 0;
    return 1;
}

static APART int space(builder *b, uint32_t node, uint32_t off, uint32_t len, context ctx)
{
    size_t ignored;
    if (!flush_word(b)) return 0;
    if (!b->line_started || b->has_gap) return 1;
    if (!measure(b, node, off, " ", 1, ctx, AMDT_FRAGMENT_SPACE, &b->gap, &ignored))
        return 0;
    b->gap.length = len;
    b->has_gap = 1;
    return 1;
}

static int ascii_space(unsigned char c)
{ return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v'; }

static int append_word(builder *b, amdt_fragment f)
{
    void *p = b->word;
    if (b->word_count >= b->opt.max_fragments - b->layout->fragment_count)
        return fail(b, AMDT_LIMIT);
    if (!reserve(b, &p, &b->word_cap, b->word_count+1,
                 b->opt.max_fragments, sizeof(f))) return 0;
    b->word = p;
    b->word[b->word_count++] = f;
    b->word_width += f.advance;
    return 1;
}

/* A picture is a word of its own. -1: there is none, but a text. */
static APART int picture(builder *b, uint32_t id, uint32_t owner, context ctx)
{
    amdt_fragment f;
    amdt_caret start, end;
    uint32_t width, height;
    if (!b->opt.picture || !b->opt.picture(b->opt.picture_context, id, b->opt.max_extent, &width, &height)) return -1;
    if ((!b->active && !begin(b, owner, ctx, 0)) || !flush_word(b)) return 0;
    memset(&f, 0, sizeof(f));
    amdt_picture_range(b->doc, id, &start, &end);
    f.node = start.node; f.offset = start.offset;
    if (!b->opt.picture(b->opt.picture_context, id, b->opt.width - b->line.x, &f.advance, &f.ascent))
        return fail(b, AMDT_INVALID_ARGUMENT);
    if (f.advance < width) b->layout->squeezed = 1;
    if (f.advance > b->opt.max_extent || f.ascent > b->opt.max_extent) return fail(b, AMDT_LIMIT);
    f.style = ctx.style; f.link = ctx.link; f.image = id; f.flags = AMDT_FRAGMENT_PICTURE;
    f.cell = AMDT_NONE;
    return append_word(b, f) && flush_word(b);
}

/* Tabs in literal blocks advance to a measured-space stop relative to the
 * current line origin. Inline code uses a fixed-width blank so pending word
 * reflow does not depend on the previous line's horizontal position. */
static int literal_tab(builder *b,uint32_t id,uint32_t offset,context ctx)
{
    amdt_fragment f;
    size_t used;
    uint32_t stop;
    if (!measure(b,id,offset," ",1,ctx,AMDT_FRAGMENT_TAB,&f,&used)) return 0;
    if (!f.advance) return fail(b,AMDT_INVALID_ARGUMENT);
    if (f.advance>b->opt.max_extent/b->opt.tab_columns) return fail(b,AMDT_LIMIT);
    stop=f.advance*b->opt.tab_columns;
    if (!b->literal) {
        f.advance=stop;
        return append_word(b,f);
    }
    f.advance=stop-(b->right-b->line.x)%stop;
    if (!b->literal_code && b->line_started &&
        (uint64_t)b->right+f.advance>b->opt.width) {
        if (!wrap_line(b)) return 0;
        f.advance=stop;
    }
    return emit(b,f);
}

static int prepare_breaks(builder *b,const char *s,size_t n,amdt_style style)
{
    void *p=b->breaks;
    size_t i;
    amdt_status status;
    if(!reserve(b,&p,&b->break_cap,n,AMDT_LAYOUT_BREAK_LIMIT,1)) return 0;
    b->breaks=p;
    memset(b->breaks,0,n);
    status=b->opt.breaks(b->opt.break_context,s,n,style,b->breaks);
    if(status!=AMDT_OK) return fail(b,status);
    for(i=0;i<n;++i) {
        if(!(i&4095u) && !poll(b)) return 0;
        if(b->breaks[i]>1 || (b->breaks[i] &&
           (i+1==n || ((unsigned char)s[i+1]&0xc0u)==0x80u)))
            return fail(b,AMDT_INVALID_ARGUMENT);
    }
    return 1;
}

static APART int text_node(builder *b, uint32_t id, const amdt_node *n, context ctx)
{
    amdt_view v = amdt_string(b->doc, n->text);
    size_t pos = 0, end, used;
    amdt_fragment f;
    int pre = b->literal || (ctx.style.flags & AMDT_STYLE_CODE);
    while (pos < v.length) {
        if (!poll(b)) return 0;
        if (b->literal && (v.data[pos] == '\n' || v.data[pos] == '\r')) {
            if (!finish_line(b)) return 0;
            if (v.data[pos] == '\r' && pos+1 < v.length && v.data[pos+1] == '\n') ++pos;
            ++pos;
        } else if (pre && v.data[pos]=='\t') {
            if (!literal_tab(b,id,(uint32_t)pos,ctx)) return 0;
            ++pos;
        } else if (!pre && ascii_space((unsigned char)v.data[pos])) {
            if (!space(b, id, (uint32_t)pos, 1, ctx)) return 0;
            ++pos;
        } else {
            end = pos+1;
            while (end < v.length && !(pre && v.data[end]=='\t') &&
                   !(b->literal ? (v.data[end] == '\n' || v.data[end] == '\r')
                    : !pre && ascii_space((unsigned char)v.data[end]))) {
                if (!(end & 4095u) && !poll(b)) return 0;
                ++end;
            }
            {
                const size_t start=pos;
                const int segmented=!pre && b->opt.breaks;
                int units=!b->opt.span;
                if(segmented && !prepare_breaks(b,v.data+start,end-start,ctx.style)) return 0;
                while(pos<end) {
                    size_t unit_end=end,i;
                    if(segmented) {
                        for(i=pos;i+1<end;++i) {
                            if(b->breaks[i-start]) { unit_end=i+1; break; }
                        }
                    }
                    for(;pos<unit_end;pos+=used) {
                        if(!units) {
                            if(!whole(b,id,(uint32_t)pos,v.data+pos,unit_end-pos,ctx,&f,&used)) return 0;
                            if(!used) { units=1; continue; }
                        } else if(!measure(b,id,(uint32_t)pos,v.data+pos,unit_end-pos,ctx,0,&f,&used))
                            return 0;
                        if(b->literal) {
                            if(!b->literal_code && b->line_started && (uint64_t)b->right+f.advance>b->opt.width &&
                               !wrap_line(b)) return 0;
                            if(!emit(b,f)) return 0;
                        } else if(!append_word(b,f)) return 0;
                    }
                    /* No generated gap or byte: a legal break is only
                     * an opportunity to commit the preceding word. */
                    if(unit_end<end && !flush_word(b)) return 0;
                }
            }
        }
    }
    return 1;
}

/* Both call each other for every level of the document: what they keep on the
 * stack counts up to DEPTH_LIMIT times, so the context goes by reference. */
static int walk(builder *b, uint32_t id, const context *outer, uint32_t owner, unsigned depth);

static int children(builder *b, const amdt_node *n, const context *ctx, uint32_t owner, unsigned depth)
{
    uint32_t i;
    for (i = n->first_child; i != AMDT_NONE; i = amdt_get_node(b->doc, i)->next_sibling)
        if (!walk(b, i, ctx, owner, depth+1)) return 0;
    return 1;
}

static int blank_marker(builder *b, context ctx)
{
    if (!ctx.mark || ctx.mark->used) return 1;
    return end_block(b) && begin(b, ctx.mark->item, ctx, 0) && end_block(b);
}

/* Two-pass table layout. First measure natural and indivisible widths;
 * second wrap each cell to its assigned width, merge bands and retain boxes.
 * Cell layouts are temporary and share the caller's allocator/limits. */
typedef struct {
    uint32_t min, preferred, width, x, box, word;
    amdt_layout *cell;
} table_column;

static int cell_layout(builder *b,uint32_t id,uint32_t width,context ctx,
                       unsigned depth,amdt_layout **out)
{
    builder c;
    amdt_allocator a=b->layout->alloc;
    *out=NULL;
    memset(&c,0,sizeof(c));
    c.doc=b->doc; c.opt=b->opt; c.opt.width=width; c.opt.block_gap=0; c.opt.gap=NULL; c.opt.origin_y=0;
    c.steps=b->steps; /* a table of short cells asks no more often than text */
    /* without spans the widest unit is the least width of a column */
    if (width==b->opt.max_extent && !c.opt.span) c.opt.merge=0;
    c.layout=a.allocate(a.context,sizeof(*c.layout));
    if (!c.layout) return fail(b,AMDT_OUT_OF_MEMORY);
    memset(c.layout,0,sizeof(*c.layout)); c.layout->alloc=a; c.layout->doc=b->doc;
    ctx.indent=ctx.quotes=0; ctx.mark=NULL;
    if (!walk(&c,id,&ctx,id,depth) || !end_block(&c)) {
        amdt_layout_free(c.layout);
        fail(b,c.error==AMDT_OK?AMDT_INVALID_ARGUMENT:c.error);
    } else *out=c.layout;
    b->steps=c.steps;
    if (c.word) a.release(a.context,c.word);
    if (c.breaks) a.release(a.context,c.breaks);
    return *out!=NULL;
}

/* The layouts of the cells of a table from measuring them, in order: one that
 * is no wider than its column needs no other. */
typedef struct {
    amdt_layout **cell;
    size_t count, cap, next;
} table_cells;

static void cells_free(builder *b,table_cells *c)
{
    size_t i;
    if (!c->cell) return;
    for(i=0;i<c->count;++i) amdt_layout_free(c->cell[i]);
    b->layout->alloc.release(b->layout->alloc.context,c->cell);
}

/* With opt.span the least width of a column is its longest word. `keep` NULL:
 * the layouts are not kept. */
static int table_measure(builder *b,uint32_t table,table_column *cols,uint32_t n,
                         context ctx,unsigned depth,table_cells *keep)
{
    const amdt_node *t=amdt_get_node(b->doc,table);
    uint32_t g,r,id,j,k;
    uint64_t measured=0,cells=0;
    for(g=t->first_child;g!=AMDT_NONE;g=amdt_get_node(b->doc,g)->next_sibling) {
        const amdt_node *group=amdt_get_node(b->doc,g);
        for(r=group->first_child;r!=AMDT_NONE;r=amdt_get_node(b->doc,r)->next_sibling) {
            const amdt_node *row=amdt_get_node(b->doc,r);
            j=0;
            for(id=row->first_child;id!=AMDT_NONE;id=amdt_get_node(b->doc,id)->next_sibling) {
                amdt_layout *l=NULL;
                const amdt_node *cell=amdt_get_node(b->doc,id);
                if (!poll(b)) return 0;
                if (j>=n || (cell->kind!=AMDT_TABLE_CELL && cell->kind!=AMDT_TABLE_HEADER))
                    return fail(b,AMDT_INVALID_ARGUMENT);
                if (++cells>(uint64_t)b->opt.max_table_cells-b->layout->cell_count)
                    return fail(b,AMDT_LIMIT);
                if (!cell_layout(b,id,b->opt.max_extent,ctx,depth+3,&l)) return 0;
                measured+=l->fragment_count;
                if (measured>b->opt.max_fragments) {
                    amdt_layout_free(l); return fail(b,AMDT_LIMIT);
                }
                if (cols[j].preferred<l->width) cols[j].preferred=l->width;
                if (b->opt.span) { if (cols[j].min<l->word) cols[j].min=l->word; }
                else for(k=0;k<l->fragment_count;++k) {
                    if (!(k&4095u) && !poll(b)) { amdt_layout_free(l); return 0; }
                    if (cols[j].min<least(&l->fragments[k])) cols[j].min=least(&l->fragments[k]);
                }
                if (keep) {
                    void *p=keep->cell;
                    if (!reserve(b,&p,&keep->cap,keep->count+1,b->opt.max_table_cells,sizeof(l))) {
                        amdt_layout_free(l); return 0;
                    }
                    keep->cell=p; keep->cell[keep->count++]=l;
                } else amdt_layout_free(l);
                ++j;
            }
            if (j!=n) return fail(b,AMDT_INVALID_ARGUMENT);
        }
    }
    return 1;
}

static int table_widths(builder *b,table_column *cols,uint32_t n,uint32_t indent,
                        uint32_t *total)
{
    uint32_t j,pad=b->opt.table_padding,x=indent,padding;
    uint64_t minimum=0,preferred=0,target,extra,flex,left;
    if (!add_coord(b,pad,pad,&padding)) return 0;
    for(j=0;j<n;++j) {
        uint32_t lo=cols[j].min?cols[j].min:1;
        uint32_t hi=cols[j].preferred>lo?cols[j].preferred:lo;
        if (!poll(b)) return 0;
        if (!add_coord(b,lo,padding,&cols[j].min) ||
            !add_coord(b,hi,padding,&cols[j].preferred)) return 0;
        minimum+=cols[j].min; preferred+=cols[j].preferred;
    }
    if (minimum>(uint64_t)b->opt.max_extent-indent) return fail(b,AMDT_LIMIT);
    target=b->opt.width-indent;
    if (target<minimum) target=minimum; /* explicit horizontal overflow */
    if (target>=preferred) target=preferred;
    else b->layout->squeezed=1;
    extra=left=target-minimum; flex=preferred-minimum;
    for(j=0;j<n;++j) {
        uint64_t share=flex?extra*(cols[j].preferred-cols[j].min)/flex:0;
        cols[j].width=cols[j].min+(uint32_t)share;
        left-=share;
    }
    for(j=0;j<n && left;++j) if (cols[j].width<cols[j].preferred) {
        ++cols[j].width; --left;
    }
    if (left) return fail(b,AMDT_LIMIT);
    for(j=0;j<n;++j) {
        cols[j].x=x;
        if (!add_coord(b,x,cols[j].width,&x)) return 0;
    }
    *total=x-indent;
    return 1;
}

static int table_words_fit(const builder *b,table_column *cols,uint32_t n,uint32_t indent)
{
    uint64_t need=(uint64_t)indent+2u*(uint64_t)n*b->opt.table_padding;
    uint32_t j;
    for(j=0;j<n;++j) need+=cols[j].word=cols[j].min?cols[j].min:1;
    return need<=b->opt.width;
}

static int table_add_box(builder *b,table_column *col,uint32_t table,uint32_t row,
                          uint32_t id,uint32_t j,uint32_t y)
{
    amdt_layout *l=b->layout;
    const amdt_node *node=amdt_get_node(b->doc,id);
    void *p=l->cells;
    amdt_cell_box *box;
    if (!reserve(b,&p,&l->cell_cap,l->cell_count+1,b->opt.max_table_cells,sizeof(*box)))
        return 0;
    l->cells=p; col->box=(uint32_t)l->cell_count++;
    box=&l->cells[col->box];
    memset(box,0,sizeof(*box));
    box->table=table; box->row=row; box->node=id; box->column=j;
    box->x=col->x; box->y=y; box->width=col->width; box->alignment=node->alignment;
    if (node->kind==AMDT_TABLE_HEADER) box->flags=AMDT_CELL_HEADER;
    return 1;
}

static int table_band(builder *b,table_column *cols,uint32_t n,uint32_t row,
                      uint32_t band,uint32_t width,context ctx)
{
    amdt_layout *l=b->layout;
    amdt_line line;
    uint32_t j,k,h,bottom,pad=b->opt.table_padding,table_right;
    void *p;
    memset(&line,0,sizeof(line));
    line.block=row; line.item=AMDT_NONE; line.x=ctx.indent; line.y=l->height;
    line.width=width; line.quote_depth=ctx.quotes; line.flags=AMDT_LINE_TABLE;
    line.ascent=b->opt.min_ascent; line.descent=b->opt.min_descent;
    line.first_fragment=(uint32_t)l->fragment_count;
    if (!add_coord(b,ctx.indent,width,&table_right)) return 0;
    if (table_right>b->opt.width) line.flags|=AMDT_LINE_OVERFLOW;
    for(j=0;j<n;++j) {
        const amdt_layout *cell=cols[j].cell;
        const amdt_line *cl=amdt_layout_line(cell,band);
        const amdt_cell_box *box=&l->cells[cols[j].box];
        uint32_t content=box->width-2u*pad,shift=0,origin;
        if (!poll(b)) return 0;
        if (!cl) continue;
        if (cl->width>content) return fail(b,AMDT_LIMIT);
        if (box->alignment==AMDT_ALIGN_CENTER) shift=(content-cl->width)/2u;
        else if (box->alignment==AMDT_ALIGN_RIGHT) shift=content-cl->width;
        if (!add_coord(b,box->x,pad+shift,&origin)) return 0;
        if (line.ascent<cl->ascent) line.ascent=cl->ascent;
        if (line.descent<cl->descent) line.descent=cl->descent;
        for(k=0;k<cl->fragment_count;++k) {
            amdt_fragment f=cell->fragments[cl->first_fragment+k];
            p=l->fragments;
            if (!poll(b) || !add_coord(b,origin,f.x,&f.x) ||
                !reserve(b,&p,&l->fragment_cap,l->fragment_count+1,b->opt.max_fragments,sizeof(f)))
                return 0;
            l->fragments=p; f.cell=cols[j].box;
            l->fragments[l->fragment_count++]=f;
        }
    }
    if (!add_coord(b,line.ascent,line.descent,&h) || !add_coord(b,l->height,h,&bottom))
        return 0;
    line.fragment_count=(uint32_t)l->fragment_count-line.first_fragment;
    if (ctx.mark && !ctx.mark->used) {
        line.item=ctx.mark->item; line.ordinal=ctx.mark->ordinal; ctx.mark->used=1;
    }
    p=l->lines;
    if (!reserve(b,&p,&l->line_cap,l->line_count+1,b->opt.max_lines,sizeof(line))) return 0;
    l->lines=p; l->lines[l->line_count++]=line; l->height=bottom;
    if (l->width<table_right) l->width=table_right;
    return 1;
}

static int table_row(builder *b,table_column *cols,uint32_t n,uint32_t table,uint32_t row,
                     uint32_t width,context ctx,unsigned depth,table_cells *kept)
{
    amdt_layout *l=b->layout;
    uint32_t id=amdt_get_node(b->doc,row)->first_child,j,band,count=0,y=l->height;
    uint32_t pad=b->opt.table_padding;
    uint64_t fragments=0,lines=0;
    int ok=0;
    for(j=0;j<n;++j) {
        if (!poll(b)) goto done;
        if (id==AMDT_NONE) { fail(b,AMDT_INVALID_ARGUMENT); goto done; }
        if (kept->next<kept->count) {
            cols[j].cell=kept->cell[kept->next]; kept->cell[kept->next++]=NULL;
            if (cols[j].cell->width>cols[j].width-2u*pad) { amdt_layout_free(cols[j].cell); cols[j].cell=NULL; }
        }
        if (!cols[j].cell && !cell_layout(b,id,cols[j].width-2u*pad,ctx,depth+3,&cols[j].cell)) goto done;
        fragments+=cols[j].cell->fragment_count; lines+=cols[j].cell->line_count;
        /* Bound aggregate temporary row storage, not only each cell. */
        if (fragments>b->opt.max_fragments || lines>b->opt.max_lines) {
            fail(b,AMDT_LIMIT); goto done;
        }
        if (!table_add_box(b,&cols[j],table,row,id,j,y)) goto done;
        if (count<cols[j].cell->line_count) count=(uint32_t)cols[j].cell->line_count;
        id=amdt_get_node(b->doc,id)->next_sibling;
    }
    if (id!=AMDT_NONE) { fail(b,AMDT_INVALID_ARGUMENT); goto done; }
    if (!add_coord(b,l->height,pad,&l->height)) goto done;
    for(band=0;band<count;++band)
        if (!table_band(b,cols,n,row,band,width,ctx)) goto done;
    if (!add_coord(b,l->height,pad,&l->height)) goto done;
    for(j=0;j<n;++j) l->cells[cols[j].box].height=l->height-y;
    ok=1;
done:
    for(j=0;j<n;++j) { amdt_layout_free(cols[j].cell); cols[j].cell=NULL; }
    return ok;
}

static APART int layout_table(builder *b,uint32_t id,const context *outer,unsigned depth)
{
    context ctx=*outer;
    amdt_layout *l=b->layout;
    const amdt_node *t=amdt_get_node(b->doc,id);
    uint32_t n=t->table_columns,g,r,width;
    table_column *cols;
    table_cells kept={NULL,0,0,0};
    int ok=0;
    if (!end_block(b)) return 0;
    if (!n || n>b->opt.max_table_columns || n>b->opt.max_table_cells-l->cell_count ||
        (uint64_t)n*sizeof(*cols)>SIZE_MAX) return fail(b,AMDT_LIMIT);
    cols=l->alloc.allocate(l->alloc.context,(size_t)n*sizeof(*cols));
    if (!cols) return fail(b,AMDT_OUT_OF_MEMORY);
    memset(cols,0,(size_t)n*sizeof(*cols));
    if (!table_measure(b,id,cols,n,ctx,depth,b->opt.span?&kept:NULL)) goto done;
    if (b->opt.span && !table_words_fit(b,cols,n,ctx.indent)) {
        /* No room for whole words: between those and single units. */
        amdt_span_fn span=b->opt.span;
        uint32_t j;
        int measured;
        for(j=0;j<n;++j) cols[j].preferred=cols[j].min=0;
        b->opt.span=NULL; measured=table_measure(b,id,cols,n,ctx,depth,NULL); b->opt.span=span;
        if (!measured) goto done;
        for(j=0;j<n;++j) cols[j].preferred=cols[j].word;
    }
    if (!table_widths(b,cols,n,ctx.indent,&width)) goto done;
    if (!gap_before(b,id)) goto done;
    for(g=t->first_child;g!=AMDT_NONE;g=amdt_get_node(b->doc,g)->next_sibling)
        for(r=amdt_get_node(b->doc,g)->first_child;r!=AMDT_NONE;r=amdt_get_node(b->doc,r)->next_sibling)
            if (!table_row(b,cols,n,id,r,width,ctx,depth,&kept)) goto done;
    ok=1;
done:
    cells_free(b,&kept);
    l->alloc.release(l->alloc.context,cols);
    return ok;
}

static APART int walk_list(builder *b, const amdt_node *n, const context *outer, unsigned depth)
{
    context ctx = *outer;
    uint32_t i, ordinal;
    if (!end_block(b) || !blank_marker(b, ctx)) return 0;
    ctx.indent = indent_more(b, ctx.indent);
    ordinal = n->kind == AMDT_ORDERED_LIST ? n->ordered_start : 0;
    for (i = n->first_child; i != AMDT_NONE; i = amdt_get_node(b->doc, i)->next_sibling) {
        marker mark = {i, ordinal, 0};
        context item = ctx;
        item.mark = &mark;
        if (!walk(b, i, &item, i, depth+1) || !blank_marker(b, item)) return 0;
        if (n->kind == AMDT_ORDERED_LIST && i != n->last_child) {
            if (ordinal == UINT32_MAX) return fail(b, AMDT_LIMIT);
            ++ordinal;
        }
    }
    return 1;
}

static int walk(builder *b, uint32_t id, const context *outer, uint32_t owner, unsigned depth)
{
    const amdt_node *n = amdt_get_node(b->doc, id);
    context ctx = *outer;
    if (!poll(b)) return 0;
    if (depth > DEPTH_LIMIT) return fail(b, AMDT_LIMIT);
    switch (n->kind) {
    case AMDT_DOCUMENT:
    case AMDT_TABLE_HEAD: case AMDT_TABLE_BODY: case AMDT_TABLE_ROW:
        return end_block(b) && children(b, n, &ctx, id, depth) && end_block(b);
    case AMDT_TABLE:
        return layout_table(b,id,&ctx,depth);
    case AMDT_QUOTE:
        if (!end_block(b)) return 0;
        ctx.indent = indent_more(b, ctx.indent); ++ctx.quotes;
        return children(b, n, &ctx, id, depth) && end_block(b);
    case AMDT_ORDERED_LIST: case AMDT_UNORDERED_LIST:
        return walk_list(b, n, &ctx, depth);
    case AMDT_LIST_ITEM:
        return end_block(b) && children(b, n, &ctx, id, depth) && end_block(b);
    case AMDT_HEADING: case AMDT_PARAGRAPH: case AMDT_RULE:
    case AMDT_CODE_BLOCK: case AMDT_HTML_BLOCK: case AMDT_TABLE_HEADER: case AMDT_TABLE_CELL:
        if (!end_block(b)) return 0;
        if (n->kind == AMDT_HEADING) ctx.style.heading_level = n->heading_level;
        if (n->kind == AMDT_CODE_BLOCK) ctx.style.flags |= AMDT_STYLE_CODE;
        if (n->kind == AMDT_HTML_BLOCK) ctx.style.flags |= AMDT_STYLE_LITERAL_HTML;
        if (n->kind == AMDT_TABLE_HEADER) ctx.style.flags |= AMDT_STYLE_STRONG;
        return begin(b, id, ctx, n->kind == AMDT_CODE_BLOCK || n->kind == AMDT_HTML_BLOCK) &&
               children(b, n, &ctx, id, depth) && end_block(b);
    case AMDT_EMPHASIS: ctx.style.flags |= AMDT_STYLE_EMPHASIS; break;
    case AMDT_STRONG: ctx.style.flags |= AMDT_STYLE_STRONG; break;
    case AMDT_STRIKE: ctx.style.flags |= AMDT_STYLE_STRIKE; break;
    case AMDT_LINK: ctx.style.flags |= AMDT_STYLE_LINK; ctx.link = id; break;
    case AMDT_IMAGE: ctx.style.flags |= AMDT_STYLE_IMAGE_ALT; ctx.image = id;
        switch (picture(b, id, owner, ctx)) { case 0: return 0; case 1: return 1; default: break; }
        break;
    case AMDT_INLINE_CODE: ctx.style.flags |= AMDT_STYLE_CODE; break;
    case AMDT_TEXT: case AMDT_CODE_TEXT: case AMDT_HTML_TEXT:
        if (n->kind == AMDT_HTML_TEXT) ctx.style.flags |= AMDT_STYLE_LITERAL_HTML;
        if (n->kind == AMDT_CODE_TEXT) ctx.style.flags |= AMDT_STYLE_CODE;
        return (b->active || begin(b, owner, ctx, 0)) && text_node(b, id, n, ctx);
    case AMDT_SOFT_BREAK:
        return (b->active || begin(b, owner, ctx, 0)) && space(b, id, 0, 0, ctx);
    case AMDT_HARD_BREAK:
        if ((!b->active && !begin(b, owner, ctx, 0)) || !flush_word(b)) return 0;
        b->has_gap = 0;
        return finish_line(b);
    }
    return children(b, n, &ctx, owner, depth);
}

static amdt_status layout_root(const amdt_document *doc,uint32_t root,const amdt_layout_options *o,
                               amdt_layout **out)
{
    builder b;
    context ctx;
    amdt_allocator a;
    if (!out) return AMDT_INVALID_ARGUMENT;
    *out = NULL;
    if (!doc || !o || !o->measure || !o->width || o->width > o->max_extent ||
        !o->max_lines || !o->max_fragments || !o->max_extent ||
        !o->max_table_columns || !o->max_table_cells || !o->tab_columns || o->tab_columns>64 ||
        (!!o->code_header_height != !!o->code_action_width) ||
        o->code_header_height>o->max_extent || o->code_action_width>o->max_extent ||
        !(o->min_ascent || o->min_descent) ||
        (uint64_t)o->min_ascent + o->min_descent > o->max_extent)
        return AMDT_INVALID_ARGUMENT;
    a = o->allocator;
    if (!a.allocate && !a.resize && !a.release) {
        a.allocate = a_alloc; a.resize = a_resize; a.release = a_release;
    } else if (!a.allocate || !a.resize || !a.release) return AMDT_INVALID_ARGUMENT;
    memset(&b, 0, sizeof(b));
    memset(&ctx, 0, sizeof(ctx));
    ctx.link = ctx.image = AMDT_NONE;
    b.doc = doc; b.opt = *o;
    b.layout = a.allocate(a.context, sizeof(*b.layout));
    if (!b.layout) return AMDT_OUT_OF_MEMORY;
    memset(b.layout, 0, sizeof(*b.layout));
    b.layout->alloc = a; b.layout->doc=doc; b.layout->height=o->origin_y;
    if (!walk(&b, root, &ctx, root, 0) || !end_block(&b)) {
        amdt_layout_free(b.layout);
    } else {
        *out = b.layout;
    }
    if (b.word) a.release(a.context, b.word);
    if (b.breaks) a.release(a.context, b.breaks);
    return b.error;
}


amdt_status amdt_layout_build(const amdt_document *doc,const amdt_layout_options *options,
                              amdt_layout **out)
{ return layout_root(doc,0,options,out); }

amdt_status amdt_layout_build_literal(const amdt_document *doc,uint32_t block,
                                      const amdt_layout_options *options,amdt_layout **out)
{
    const amdt_node *n=amdt_get_node(doc,block);
    if(!out) return AMDT_INVALID_ARGUMENT;
    *out=NULL;
    if(!n || (n->kind!=AMDT_CODE_BLOCK && n->kind!=AMDT_HTML_BLOCK)) return AMDT_INVALID_ARGUMENT;
    return layout_root(doc,block,options,out);
}

amdt_status amdt_layout_build_subtree(const amdt_document *doc,uint32_t root,
                                      const amdt_layout_options *options,amdt_layout **out)
{ return layout_root(doc,root,options,out); }
