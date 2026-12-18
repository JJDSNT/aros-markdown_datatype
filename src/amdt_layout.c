#include "amdt_layout.h"

#include <stdlib.h>
#include <string.h>

#define DEPTH_LIMIT 128u

struct amdt_layout {
    amdt_allocator alloc;
    amdt_line *lines;
    amdt_fragment *fragments;
    size_t line_count, fragment_count, line_cap, fragment_cap;
    uint32_t width, height;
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
    amdt_fragment *word;
    size_t word_count, word_cap;
    uint64_t word_width;
    amdt_fragment gap;
    int has_gap, active, literal;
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
    o->max_lines = 200000;
    o->max_fragments = 500000;
    o->max_extent = 0x3fffffffu;
}

void amdt_layout_free(amdt_layout *l)
{
    amdt_allocator a;
    if (!l) return;
    a = l->alloc;
    if (l->lines) a.release(a.context, l->lines);
    if (l->fragments) a.release(a.context, l->fragments);
    a.release(a.context, l);
}

uint32_t amdt_layout_line_count(const amdt_layout *l) { return l ? (uint32_t)l->line_count : 0; }
uint32_t amdt_layout_fragment_count(const amdt_layout *l) { return l ? (uint32_t)l->fragment_count : 0; }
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

static int poll(builder *b)
{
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

static int begin(builder *b, uint32_t block, context ctx, int literal)
{
    amdt_layout *l = b->layout;
    if (l->line_count && !add_coord(b, l->height, b->opt.block_gap, &l->height))
        return 0;
    b->active = 1; b->literal = literal; b->block_context = ctx;
    reset_line(b, block);
    return 1;
}

static int finish_line(builder *b)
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

static int emit(builder *b, amdt_fragment f)
{
    amdt_layout *l = b->layout;
    void *p = l->fragments;
    uint32_t right;
    if (!poll(b) || !add_coord(b, b->right, f.advance, &right) ||
        !reserve(b, &p, &l->fragment_cap, l->fragment_count+1,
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

static int flush_word(builder *b)
{
    size_t i;
    uint32_t available = b->opt.width - b->line.x;
    uint64_t gap = b->line_started && b->has_gap ? b->gap.advance : 0;
    if (!b->word_count) return 1;
    if (b->line_started && (uint64_t)b->right + gap + b->word_width > b->opt.width) {
        if (!finish_line(b)) return 0;
    } else if (b->line_started && b->has_gap && !emit(b, b->gap)) return 0;
    b->has_gap = 0;
    for (i = 0; i < b->word_count; ++i) {
        amdt_fragment f = b->word[i];
        /* Whole words move intact. Only an overlong word may split at the
         * provider's unit boundary. One overwide unit is emitted, not looped. */
        if (b->word_width > available && b->line_started &&
            (uint64_t)b->right + f.advance > b->opt.width && !finish_line(b))
            return 0;
        if (!emit(b, f)) return 0;
    }
    b->word_count = 0; b->word_width = 0;
    return 1;
}

static int end_block(builder *b)
{
    if (!b->active) return 1;
    if (!flush_word(b)) return 0;
    /* A terminal newline in a literal block already closed its last line. */
    if ((b->line_started || !b->literal ||
         b->layout->line_count == 0 ||
         b->layout->lines[b->layout->line_count-1].block != b->line.block) &&
        !finish_line(b)) return 0;
    b->active = 0; b->has_gap = 0;
    return 1;
}

static int measure(builder *b, uint32_t node, uint32_t off, const char *s,
                   size_t n, context ctx, unsigned flags, amdt_fragment *f,
                   size_t *consumed)
{
    amdt_metrics m = {0,0,0,0};
    if (!poll(b)) return 0;
    if (!n || !b->opt.measure(b->opt.measure_context, s, n, ctx.style, &m) ||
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
    *consumed = m.bytes;
    return 1;
}

static int space(builder *b, uint32_t node, uint32_t off, uint32_t len, context ctx)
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

static int text_node(builder *b, uint32_t id, const amdt_node *n, context ctx)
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
        } else if (!pre && ascii_space((unsigned char)v.data[pos])) {
            if (!space(b, id, (uint32_t)pos, 1, ctx)) return 0;
            ++pos;
        } else {
            end = pos+1;
            while (end < v.length &&
                   !(b->literal ? (v.data[end] == '\n' || v.data[end] == '\r')
                    : !pre && ascii_space((unsigned char)v.data[end]))) {
                if (!(end & 4095u) && !poll(b)) return 0;
                ++end;
            }
            for (; pos < end; pos += used) {
                if (!measure(b, id, (uint32_t)pos, v.data+pos, end-pos, ctx, 0, &f, &used))
                    return 0;
                if (b->literal) {
                    if (b->line_started && (uint64_t)b->right + f.advance > b->opt.width &&
                        !finish_line(b)) return 0;
                    if (!emit(b, f)) return 0;
                } else if (!append_word(b, f)) return 0;
            }
        }
    }
    return 1;
}

static int walk(builder *b, uint32_t id, context ctx, uint32_t owner, unsigned depth);

static int children(builder *b, const amdt_node *n, context ctx, uint32_t owner, unsigned depth)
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

static int walk(builder *b, uint32_t id, context ctx, uint32_t owner, unsigned depth)
{
    const amdt_node *n = amdt_get_node(b->doc, id);
    uint32_t i, ordinal;
    if (!poll(b)) return 0;
    if (depth > DEPTH_LIMIT) return fail(b, AMDT_LIMIT);
    switch (n->kind) {
    case AMDT_DOCUMENT:
    case AMDT_TABLE: case AMDT_TABLE_HEAD: case AMDT_TABLE_BODY: case AMDT_TABLE_ROW:
        return end_block(b) && children(b, n, ctx, id, depth) && end_block(b);
    case AMDT_QUOTE:
        if (!end_block(b)) return 0;
        ctx.indent = indent_more(b, ctx.indent); ++ctx.quotes;
        return children(b, n, ctx, id, depth) && end_block(b);
    case AMDT_ORDERED_LIST: case AMDT_UNORDERED_LIST:
        if (!end_block(b) || !blank_marker(b, ctx)) return 0;
        ctx.indent = indent_more(b, ctx.indent);
        ordinal = n->kind == AMDT_ORDERED_LIST ? n->ordered_start : 0;
        for (i = n->first_child; i != AMDT_NONE; i = amdt_get_node(b->doc, i)->next_sibling) {
            marker mark = {i, ordinal, 0};
            context item = ctx;
            item.mark = &mark;
            if (!walk(b, i, item, i, depth+1) || !blank_marker(b, item)) return 0;
            if (n->kind == AMDT_ORDERED_LIST && i != n->last_child) {
                if (ordinal == UINT32_MAX) return fail(b, AMDT_LIMIT);
                ++ordinal;
            }
        }
        return 1;
    case AMDT_LIST_ITEM:
        return end_block(b) && children(b, n, ctx, id, depth) && end_block(b);
    case AMDT_HEADING: case AMDT_PARAGRAPH: case AMDT_RULE:
    case AMDT_CODE_BLOCK: case AMDT_HTML_BLOCK: case AMDT_TABLE_HEADER: case AMDT_TABLE_CELL:
        if (!end_block(b)) return 0;
        if (n->kind == AMDT_HEADING) ctx.style.heading_level = n->heading_level;
        if (n->kind == AMDT_CODE_BLOCK) ctx.style.flags |= AMDT_STYLE_CODE;
        if (n->kind == AMDT_HTML_BLOCK) ctx.style.flags |= AMDT_STYLE_LITERAL_HTML;
        if (n->kind == AMDT_TABLE_HEADER) ctx.style.flags |= AMDT_STYLE_STRONG;
        return begin(b, id, ctx, n->kind == AMDT_CODE_BLOCK || n->kind == AMDT_HTML_BLOCK) &&
               children(b, n, ctx, id, depth) && end_block(b);
    case AMDT_EMPHASIS: ctx.style.flags |= AMDT_STYLE_EMPHASIS; break;
    case AMDT_STRONG: ctx.style.flags |= AMDT_STYLE_STRONG; break;
    case AMDT_STRIKE: ctx.style.flags |= AMDT_STYLE_STRIKE; break;
    case AMDT_LINK: ctx.style.flags |= AMDT_STYLE_LINK; ctx.link = id; break;
    case AMDT_IMAGE: ctx.style.flags |= AMDT_STYLE_IMAGE_ALT; ctx.image = id; break;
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
    return children(b, n, ctx, owner, depth);
}

amdt_status amdt_layout_build(const amdt_document *doc, const amdt_layout_options *o,
                              amdt_layout **out)
{
    builder b;
    context ctx;
    amdt_allocator a;
    if (!out) return AMDT_INVALID_ARGUMENT;
    *out = NULL;
    if (!doc || !o || !o->measure || !o->width || o->width > o->max_extent ||
        !o->max_lines || !o->max_fragments || !o->max_extent ||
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
    b.layout->alloc = a;
    if (!walk(&b, 0, ctx, 0, 0) || !end_block(&b)) {
        amdt_layout_free(b.layout);
    } else {
        *out = b.layout;
    }
    if (b.word) a.release(a.context, b.word);
    return b.error;
}
