#include "amdt_textrows.h"
#include "amdt_layout.h"
#include "amdt_pool.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_LEVELS 64u

/* Looks for the document text behind some bytes of the rows. */
typedef struct {
    uint32_t first, limit;           /* bytes of the text */
    uint32_t last_run, indented_run; /* AMDT_NONE: no tabs before the first */
    amdt_caret start, end;
    int found;
    /* The other way round, when range is set: */
    const amdt_selection *range;
    amdt_textpart *parts;
    uint32_t capacity, count;
} locator;

typedef struct {
    locator *locate; /* NULL when the rows are wanted */
    const amdt_document *doc;
    const amdt_textrows_options *opt;
    amdt_textrows out;
    uint32_t run_cap, text_cap, row_first, right;
    uint32_t digit, indent;
    uint32_t block, link; /* of what put() adds */
    amdt_status error;
} builder;

/* Convert one scalar to 0..4 output bytes; returns the input bytes used. */
static size_t convert(const unsigned char *s, size_t n, char out[4], size_t *count)
{
    uint32_t c = s[0];
    size_t used = 1, i;
    const char *text = NULL;
    if (c >= 0xf0) { c &= 7; used = 4; }
    else if (c >= 0xe0) { c &= 15; used = 3; }
    else if (c >= 0xc0) { c &= 31; used = 2; }
    if (used > n) used = n; /* cannot happen: the model holds valid UTF-8 */
    for (i = 1; i < used; ++i) c = (c << 6) | (s[i] & 63u);

    *count = 1;
    if (c < 0x20 || c == 0xa0) out[0] = ' ';
    else if (c < 0x7f) out[0] = (char)c;
    else if (c < 0xa0) out[0] = '?';
    else if (c == 0xad || (c >= 0x300 && c <= 0x36f) || (c >= 0x200b && c <= 0x200f) ||
             (c >= 0x202a && c <= 0x202e) || (c >= 0x2060 && c <= 0x2069) ||
             (c >= 0xfe00 && c <= 0xfe0f) || c == 0xfeff ||
             (c >= 0x1f3fb && c <= 0x1f3ff) || c >= 0xe0000) *count = 0;
    else if (c <= 0xff) out[0] = (char)c;
    else if ((c >= 0x2010 && c <= 0x2015) || c == 0x2212 || c == 0x2500 || c == 0x2501) out[0] = '-';
    else if ((c >= 0x2018 && c <= 0x201b) || c == 0x2032) out[0] = '\'';
    else if ((c >= 0x201c && c <= 0x201f) || c == 0x2033) out[0] = '"';
    else if (c == 0x2022 || c == 0x2023 || c == 0x25cf || c == 0x25e6) out[0] = (char)0xb7;
    else if (c == 0x2502 || c == 0x2503) out[0] = '|';
    else if (c > 0x2503 && c <= 0x257f) out[0] = '+';
    else if (c >= 0x2000 && c <= 0x200a) out[0] = ' ';
    else if (c == 0x2026) text = "...";
    else if (c == 0x20ac) text = "EUR";
    else if (c == 0x2122) text = "(TM)";
    else if (c == 0x2190) text = "<-";
    else if (c == 0x2192) text = "->";
    else out[0] = '?';
    if (text) { *count = strlen(text); memcpy(out, text, *count); }
    return used;
}

size_t amdt_text_unit(const char *utf8, size_t length, char bytes[4], size_t *count)
{ return convert((const unsigned char *)utf8, length, bytes, count); }

size_t amdt_text_latin1(const char *utf8, size_t length, char *out)
{
    const unsigned char *s = (const unsigned char *)utf8;
    char bytes[4];
    size_t i = 0, n = 0, count;
    while (i < length) {
        if (s[i] == '\n' || s[i] == '\t') { out[n++] = (char)s[i++]; continue; }
        i += convert(s + i, length - i, bytes, &count);
        memcpy(out + n, bytes, count);
        n += count;
    }
    return n;
}

uint32_t amdt_text_missing(const amdt_document *doc)
{
    uint32_t i, missing = 0, nodes = (uint32_t)amdt_node_count(doc);
    for (i = 0; i < nodes; ++i) {
        amdt_view v = amdt_string(doc, amdt_get_node(doc, i)->text);
        size_t at = 0, count;
        char bytes[4];
        while (at < v.length) {
            if ((unsigned char)v.data[at] < 0x80) { ++at; continue; }
            at += convert((const unsigned char *)v.data + at, v.length - at, bytes, &count);
            missing += count == 1 && bytes[0] == '?';
        }
    }
    return missing;
}

static int measure(void *context, const char *utf8, size_t available, amdt_style style,
                   amdt_metrics *m)
{
    const amdt_textrows_options *o = context;
    char bytes[4];
    size_t count, i;
    (void)style;
    m->bytes = convert((const unsigned char *)utf8, available, bytes, &count);
    m->advance = 0;
    for (i = 0; i < count; ++i) m->advance += o->advance[(unsigned char)bytes[i]];
    m->ascent = o->baseline;
    m->descent = o->height - o->baseline;
    return 1;
}

/* A word or line at once: every font of text.datatype adds up. */
static int span(void *context, const char *utf8, size_t length, amdt_style style, amdt_metrics *m)
{
    const amdt_textrows_options *o = context;
    const unsigned char *s = (const unsigned char *)utf8;
    uint32_t advance = 0;
    size_t i = 0;
    (void)style;
    while (i < length) {
        char bytes[4];
        size_t count, k;
        if (s[i] >= 0x20 && s[i] < 0x7f) { advance += o->advance[s[i++]]; continue; }
        i += convert(s + i, length - i, bytes, &count);
        for (k = 0; k < count; ++k) advance += o->advance[(unsigned char)bytes[k]];
    }
    m->bytes = length; m->advance = advance;
    m->ascent = o->baseline;
    m->descent = o->height - o->baseline;
    return 1;
}

static int grow(builder *b, void **p, uint32_t *cap, uint32_t used, uint32_t extra, size_t size)
{
    uint32_t want = *cap ? *cap : 256;
    void *n;
    if (*p && extra <= *cap - used) return 1;
    while (want - used < extra) {
        if (want > UINT32_MAX / 2 / size) { b->error = AMDT_LIMIT; return 0; }
        want *= 2;
    }
    n = realloc(*p, want * size);
    if (!n) { b->error = AMDT_OUT_OF_MEMORY; return 0; }
    *p = n; *cap = want;
    return 1;
}

/* Append bytes at x, extending the previous run when style and place allow.
 * Text beyond the 16-bit line width is dropped. */
static int put(builder *b, uint32_t x, uint32_t style, const char *bytes, uint32_t count)
{
    amdt_textrows *o = &b->out;
    amdt_textrun *run;
    uint32_t i, width = 0;
    void *p;
    for (i = 0; i < count; ++i) width += b->opt->advance[(unsigned char)bytes[i]];
    if (!count || x > AMDT_TEXTROWS_MAX_X || width > AMDT_TEXTROWS_MAX_X - x) return 1;
    p = o->text;
    if (!grow(b, &p, &b->text_cap, o->text_length, count, 1)) return 0;
    o->text = p;
    run = o->run_count > b->row_first ? &o->runs[o->run_count - 1] : NULL;
    if (!run || run->style != style || run->link != b->link || run->x + run->width != x) {
        p = o->runs;
        if (!grow(b, &p, &b->run_cap, o->run_count, 1, sizeof(*run))) return 0;
        o->runs = p;
        run = &o->runs[o->run_count++];
        memset(run, 0, sizeof(*run));
        run->text = o->text_length; run->x = x; run->style = style;
        run->row = o->rows; run->block = b->block; run->link = b->link;
    }
    memcpy(o->text + o->text_length, bytes, count);
    o->text_length += count;
    run->length += count; run->width += width;
    b->right = run->x + run->width;
    if (o->width < b->right) o->width = b->right;
    return 1;
}

static int end_row(builder *b)
{
    amdt_textrows *o = &b->out;
    if (o->run_count == b->row_first) {
        void *p = o->runs;
        if (!grow(b, &p, &b->run_cap, o->run_count, 1, sizeof(*o->runs))) return 0;
        o->runs = p;
        memset(&o->runs[o->run_count], 0, sizeof(*o->runs));
        o->runs[o->run_count].row = o->rows;
        o->runs[o->run_count].block = b->block;
        o->runs[o->run_count++].link = AMDT_NONE;
    }
    o->runs[o->run_count - 1].last = 1;
    b->row_first = o->run_count;
    b->right = 0;
    ++o->rows;
    return 1;
}

static int put_rule(builder *b, uint32_t x, uint32_t width)
{
    uint32_t dash = b->opt->advance['-'], used = 0;
    if (!dash) return 1;
    for (; dash <= width - used; used += dash)
        if (!put(b, x + used, 0, "-", 1)) return 0;
    return 1;
}

static uint32_t parent_of(const builder *b, uint32_t id)
{ return id == AMDT_NONE ? AMDT_NONE : amdt_get_node(b->doc, id)->parent; }

static int is_list(const amdt_node *n)
{ return n->kind == AMDT_UNORDERED_LIST || n->kind == AMDT_ORDERED_LIST; }

/* Quote bars and the list marker, one indent level per enclosing container. */
static int put_prefix(builder *b, const amdt_line *line)
{
    uint32_t level[MAX_LEVELS], item[MAX_LEVELS], count = 0, child = line->block, id, i;
    const amdt_node *self = amdt_get_node(b->doc, line->block);
    if (is_list(self)) child = AMDT_NONE;
    for (id = line->block; id != AMDT_NONE; child = id, id = parent_of(b, id)) {
        const amdt_node *n = amdt_get_node(b->doc, id);
        if (n->kind != AMDT_QUOTE && !is_list(n)) continue;
        if (count == MAX_LEVELS) return 1;
        level[count] = id; item[count++] = child;
    }
    for (i = 0; i < count; ++i) {
        const amdt_node *n = amdt_get_node(b->doc, level[count - 1 - i]);
        uint32_t x = i * b->indent, width = 0, k;
        char text[16];
        if (n->kind == AMDT_QUOTE) { strcpy(text, "|"); x += b->digit; }
        else {
            const amdt_node *mark;
            if (line->item == AMDT_NONE || item[count - 1 - i] != line->item) continue;
            mark = amdt_get_node(b->doc, line->item);
            if (mark->task != AMDT_NOT_TASK) strcpy(text, mark->task == AMDT_TASK_CHECKED ? "[x]" : "[ ]");
            else if (n->kind == AMDT_ORDERED_LIST)
                snprintf(text, sizeof(text), "%lu%c", (unsigned long)line->ordinal, n->marker == ')' ? ')' : '.');
            else strcpy(text, "-");
        }
        for (k = 0; text[k]; ++k) width += b->opt->advance[(unsigned char)text[k]];
        if (n->kind != AMDT_QUOTE) {
            uint32_t edge = x + b->indent, need = width + b->opt->advance[' '];
            x = edge > need ? edge - need : 0;
        }
        /* Narrow windows clamp the indent: then the prefix may not fit. */
        if (x < b->right || x + width > line->x) continue;
        if (!put(b, x, 0, text, (uint32_t)strlen(text))) return 0;
    }
    return 1;
}

/* Blocks are separated by an empty row, except rows of one table and items
 * of a tight list, nested tight lists included. */
static int needs_gap(const builder *b, uint32_t a, uint32_t c)
{
    uint32_t id[2], top[2];
    int k, tight = 1;
    if (a == c) return 0;
    id[0] = a; id[1] = c;
    if (amdt_get_node(b->doc, a)->kind == AMDT_TABLE_ROW && amdt_get_node(b->doc, c)->kind == AMDT_TABLE_ROW &&
        parent_of(b, parent_of(b, a)) == parent_of(b, parent_of(b, c))) return 0;
    for (k = 0; k < 2; ++k) {
        uint32_t n, nearest = AMDT_NONE;
        top[k] = AMDT_NONE;
        for (n = id[k]; n != AMDT_NONE; n = parent_of(b, n))
            if (is_list(amdt_get_node(b->doc, n))) {
                if (nearest == AMDT_NONE) nearest = n;
                top[k] = n;
            }
        if (nearest == AMDT_NONE || !amdt_get_node(b->doc, nearest)->tight) tight = 0;
    }
    return !(tight && top[0] == top[1]);
}

/* `count` bytes were just added for `used` bytes of a node. A character that
 * gives none belongs to the one before it. */
static void note(builder *b, uint32_t count, uint32_t node, uint32_t offset, uint32_t used)
{
    locator *l = b->locate;
    uint32_t at = b->out.text_length - count;
    if (!l) return;
    if (l->range) {
        amdt_caret from = l->range->start, to = l->range->end;
        if (!count || node < from.node || (node == from.node && offset < from.offset) ||
            node > to.node || (node == to.node && offset >= to.offset)) return;
        if (l->count && l->parts[l->count - 1].end == at) l->parts[l->count - 1].end = at + count;
        else if (l->count < l->capacity) l->parts[l->count++] = (amdt_textpart){ at, at + count };
        return;
    }
    if (!l->found && count && at < l->limit && at + count > l->first) {
        l->start.node = node; l->start.offset = offset;
        l->found = 1;
    }
    if (l->found && (at < l->limit || (!count && at == l->limit))) {
        l->end.node = node; l->end.offset = offset + used;
    }
}

/* A tab before the next run. */
static void note_tab(builder *b, const amdt_fragment *f)
{
    locator *l = b->locate;
    uint32_t next = b->out.run_count;
    if (!l || l->range) return;
    if (!l->found && next == l->indented_run && next == b->row_first) {
        l->start.node = f->node; l->start.offset = f->offset;
        l->found = 1;
    }
    if (l->found && next <= l->last_run) {
        l->end.node = f->node; l->end.offset = f->offset + f->length;
    }
}

static uint32_t run_style(amdt_style s)
{
    uint32_t r = 0;
    if (s.heading_level || (s.flags & AMDT_STYLE_STRONG)) r |= AMDT_RUN_BOLD;
    if (s.heading_level == 1) r |= AMDT_RUN_UNDERLINE;
    if (s.flags & (AMDT_STYLE_EMPHASIS | AMDT_STYLE_IMAGE_ALT)) r |= AMDT_RUN_ITALIC;
    if (s.flags & AMDT_STYLE_LINK) r |= AMDT_RUN_UNDERLINE | AMDT_RUN_LINK;
    return r;
}

static int put_line(builder *b, const amdt_layout *layout, const amdt_line *line)
{
    const amdt_node *block = amdt_get_node(b->doc, line->block);
    uint32_t i, shift = block->kind == AMDT_CODE_BLOCK ? 2 * b->digit : 0;
    b->block = line->block; b->link = AMDT_NONE;
    if (!put_prefix(b, line)) return 0;
    if (block->kind == AMDT_RULE)
        return put_rule(b, line->x, b->opt->width > line->x ? b->opt->width - line->x : 0);
    for (i = 0; i < line->fragment_count; ++i) {
        const amdt_fragment *f = amdt_layout_fragment(layout, line->first_fragment + i);
        uint32_t style = run_style(f->style), x = f->x;
        amdt_view text;
        size_t at, used;
        if (f->flags & AMDT_FRAGMENT_TAB) { note_tab(b, f); continue; }
        if (x > AMDT_TEXTROWS_MAX_X) continue;
        x += shift;
        b->link = f->link;
        if (f->flags & AMDT_FRAGMENT_SPACE) {
            uint32_t before = b->out.text_length;
            if (!put(b, x, style, " ", 1)) return 0;
            if (b->out.text_length != before) note(b, 1, f->node, f->offset, f->length);
            continue;
        }
        text = amdt_string(b->doc, amdt_get_node(b->doc, f->node)->text);
        if (!b->locate && f->advance <= AMDT_TEXTROWS_MAX_X - x) { /* nothing to note or drop */
            for (at = 0; at < f->length;) {
                char bytes[64];
                size_t count = 0, k, one;
                while (at < f->length && count + 4 <= sizeof(bytes)) {
                    unsigned char c = (unsigned char)text.data[f->offset + at];
                    if (c >= 0x20 && c < 0x7f) { bytes[count++] = (char)c; ++at; continue; }
                    at += convert((const unsigned char *)text.data + f->offset + at, f->length - at, bytes + count, &one);
                    count += one;
                }
                if (!put(b, x, style, bytes, (uint32_t)count)) return 0;
                for (k = 0; k < count; ++k) x += b->opt->advance[(unsigned char)bytes[k]];
            }
            continue;
        }
        for (at = 0; at < f->length; at += used) {
            char bytes[4];
            size_t count, k;
            uint32_t before = b->out.text_length;
            used = convert((const unsigned char *)text.data + f->offset + at, f->length - at, bytes, &count);
            if (!put(b, x, style, bytes, (uint32_t)count)) return 0;
            if (!count || b->out.text_length != before)
                note(b, (uint32_t)count, f->node, (uint32_t)(f->offset + at), (uint32_t)used);
            for (k = 0; k < count; ++k) x += b->opt->advance[(unsigned char)bytes[k]];
        }
    }
    return 1;
}

static amdt_kind row_group(const builder *b, uint32_t block)
{
    return amdt_get_node(b->doc, block)->kind == AMDT_TABLE_ROW ?
        amdt_get_node(b->doc, parent_of(b, block))->kind : AMDT_DOCUMENT;
}

static amdt_status build(const amdt_document *doc, const amdt_textrows_options *options,
                         amdt_textrows *out, locator *locate)
{
    amdt_textrows_options opt;
    amdt_layout_options lo;
    amdt_layout *layout = NULL;
    amdt_pool pool;
    builder b;
    uint32_t i, n, id, previous = AMDT_NONE;
    if (!out) return AMDT_INVALID_ARGUMENT;
    memset(out, 0, sizeof(*out));
    if (!doc || !options || !options->advance || !options->advance['0'] ||
        !options->baseline || options->baseline >= options->height) return AMDT_INVALID_ARGUMENT;
    opt = *options;
    memset(&b, 0, sizeof(b));
    b.doc = doc; b.opt = &opt; b.locate = locate;
    b.block = AMDT_NONE; b.link = AMDT_NONE;
    b.digit = opt.advance['0']; b.indent = 4 * b.digit;
    if (opt.width < 8 * b.digit) opt.width = 8 * b.digit;
    amdt_layout_options_init(&lo);
    lo.width = opt.width; lo.indent = b.indent; lo.block_gap = 0;
    lo.table_padding = b.digit;
    lo.min_ascent = opt.baseline; lo.min_descent = opt.height - opt.baseline;
    lo.merge = 1;
    memset(&pool, 0, sizeof(pool));
    lo.allocator = amdt_pool_allocator(&pool);
    lo.measure = measure; lo.span = span; lo.measure_context = &opt;
    lo.cancel = opt.cancel; lo.cancel_context = opt.cancel_context;
    /* One child of the document at a time: the layout of the whole is many
     * times larger than the rows that remain. */
    for (id = amdt_get_node(doc, 0)->first_child; id != AMDT_NONE && b.error == AMDT_OK &&
         !(locate && (locate->range ? id > locate->range->end.node : b.out.text_length > locate->limit));
         id = amdt_get_node(doc, id)->next_sibling) {
        b.error = amdt_layout_build_subtree(doc, id, &lo, &layout);
        if (b.error != AMDT_OK) break;
        n = amdt_layout_line_count(layout);
        for (i = 0; i < n; ++i) {
            const amdt_line *line = amdt_layout_line(layout, i);
            if (opt.cancel && !(i & 255) && opt.cancel(opt.cancel_context)) { b.error = AMDT_CANCELLED; break; }
            if (previous != AMDT_NONE) {
                if (needs_gap(&b, previous, line->block)) {
                    if (!end_row(&b)) break;
                } else if (row_group(&b, previous) == AMDT_TABLE_HEAD && row_group(&b, line->block) == AMDT_TABLE_BODY) {
                    if (!put_rule(&b, line->x, line->width) || !end_row(&b)) break;
                }
            }
            if (!put_line(&b, layout, line)) break;
            b.link = AMDT_NONE;
            if (!end_row(&b)) break;
            b.block = AMDT_NONE; /* a gap or rule between blocks is no block */
            previous = line->block;
        }
        amdt_layout_free(layout); layout = NULL;
    }
    amdt_pool_trim(&pool);
    if (b.error != AMDT_OK) { amdt_textrows_free(&b.out); return b.error; }
    *out = b.out;
    return AMDT_OK;
}

amdt_status amdt_textrows_build(const amdt_document *doc, const amdt_textrows_options *options,
                                amdt_textrows *out)
{
    return build(doc, options, out, NULL);
}

amdt_status amdt_textrows_locate(const amdt_document *doc, const amdt_textrows_options *options,
                                 const amdt_textrows *rows,
                                 uint32_t first_run, uint32_t first_at,
                                 uint32_t last_run, uint32_t last_at, amdt_selection *out)
{
    amdt_textrows again;
    locator l;
    amdt_status status;
    uint32_t start, end, i;
    if (!out) return AMDT_INVALID_ARGUMENT;
    memset(out, 0, sizeof(*out));
    if (!rows || first_run > last_run || last_run >= rows->run_count ||
        first_at > rows->runs[first_run].length || last_at > rows->runs[last_run].length) return AMDT_INVALID_ARGUMENT;
    /* Empty runs have no place in the text: the text goes on after them. */
    for (i = first_run; i < last_run && !rows->runs[i].length; ++i) first_at = 0;
    start = rows->runs[i].length ? rows->runs[i].text + first_at : 0;
    for (end = last_run; end > i && !rows->runs[end].length; --end) last_at = rows->runs[end - 1].length;
    end = rows->runs[end].length ? rows->runs[end].text + last_at : start;
    if (start > end) return AMDT_INVALID_ARGUMENT;
    memset(&l, 0, sizeof(l));
    l.first = start; l.limit = end; l.last_run = last_run; l.indented_run = AMDT_NONE;
    if (!first_at)
        for (; i < last_run; ++i)
            if (rows->runs[i].last) { l.indented_run = first_run; break; }
    status = build(doc, options, &again, &l);
    if (status != AMDT_OK) return status;
    if (again.text_length < end || (end && memcmp(again.text, rows->text, end))) status = AMDT_INVALID_ARGUMENT;
    else if (l.found) status = amdt_selection_init(doc, l.start, l.end, out);
    amdt_textrows_free(&again);
    return status;
}

amdt_status amdt_textrows_parts(const amdt_document *doc, const amdt_textrows_options *options,
                                const amdt_selection *range, amdt_textpart *parts, uint32_t capacity, uint32_t *count)
{
    amdt_textrows again;
    locator l;
    amdt_status status;
    if (!parts || !count || !amdt_selection_valid(doc, range)) return AMDT_INVALID_ARGUMENT;
    memset(&l, 0, sizeof(l));
    l.range = range; l.parts = parts; l.capacity = capacity;
    status = build(doc, options, &again, &l);
    *count = l.count;
    if (status == AMDT_OK) amdt_textrows_free(&again);
    return status;
}

void amdt_textrows_free(amdt_textrows *rows)
{
    if (!rows) return;
    free(rows->runs); free(rows->text);
    memset(rows, 0, sizeof(*rows));
}

amdt_status amdt_text_parse(const void *bytes, size_t length, amdt_document **out)
{
    const unsigned char *s = bytes;
    unsigned char *copy;
    amdt_options opt;
    amdt_status status;
    size_t i, extra = 0, at = 0;
    if (!out) return AMDT_INVALID_ARGUMENT;
    *out = NULL;
    if (!s && length) return AMDT_INVALID_ARGUMENT;
    if (length && memchr(s, 0, length)) return AMDT_INVALID_UTF8;
    if (length >= 3 && s[0] == 0xef && s[1] == 0xbb && s[2] == 0xbf) { s += 3; length -= 3; }
    amdt_options_init(&opt);
    opt.gfm = 1; opt.footnotes = 1;
    status = amdt_parse(s, length, &opt, out);
    if (status != AMDT_INVALID_UTF8) return status;
    for (i = 0; i < length; ++i) {
        if (s[i] < 32 && s[i] != '\t' && s[i] != '\n' && s[i] != '\r' && s[i] != '\f') return status;
        extra += s[i] >= 0x80;
    }
    if (length > SIZE_MAX - extra) return AMDT_LIMIT;
    copy = malloc(length + extra);
    if (!copy) return AMDT_OUT_OF_MEMORY;
    for (i = 0; i < length; ++i) {
        if (s[i] < 0x80) copy[at++] = s[i];
        else { copy[at++] = (unsigned char)(0xc0 | (s[i] >> 6)); copy[at++] = (unsigned char)(0x80 | (s[i] & 63)); }
    }
    status = amdt_parse(copy, at, &opt, out);
    free(copy);
    return status;
}

/* ---- links ---- */

int amdt_textrows_next_link(const amdt_textrows *rows, uint32_t from, int dir,
                            uint32_t top, uint32_t bottom, uint32_t *link)
{
    /* The nearest link on the way, the nearest of those in view, and the
     * first one from the other end. Nodes are numbered in document order;
     * runs are not in it where links wrap inside table cells. */
    uint32_t near = AMDT_NONE, end = AMDT_NONE, i;
    if (!rows || !link || !dir) return 0;
    for (i = 0; i < rows->run_count; ++i) {
        const amdt_textrun *r = &rows->runs[i];
        int on = from != AMDT_NONE ? (dir > 0 ? r->link > from : r->link < from)
                                   : (dir > 0 ? r->row >= top : r->row <= bottom);
        if (r->link == AMDT_NONE) continue;
        if (end == AMDT_NONE || (dir > 0 ? r->link < end : r->link > end)) end = r->link;
        if (on && (near == AMDT_NONE || (dir > 0 ? r->link < near : r->link > near))) near = r->link;
    }
    if (end == AMDT_NONE) return 0;
    *link = near != AMDT_NONE ? near : end;
    return 1;
}

int amdt_textrows_link_at(const amdt_textrows *rows, uint32_t row, uint32_t x, uint32_t *link)
{
    uint32_t lo = 0, hi, i;
    if (!rows || !link) return 0;
    hi = rows->run_count;
    while (lo < hi) { /* the first run of the row: rows only grow */
        uint32_t mid = lo + (hi - lo) / 2;
        if (rows->runs[mid].row < row) lo = mid + 1; else hi = mid;
    }
    for (i = lo; i < rows->run_count && rows->runs[i].row == row; ++i) {
        const amdt_textrun *r = &rows->runs[i];
        if (r->link != AMDT_NONE && x >= r->x && x - r->x < r->width) { *link = r->link; return 1; }
    }
    return 0;
}

int amdt_textrows_link_box(const amdt_textrows *rows, uint32_t link, amdt_textbox *box)
{
    uint32_t i, right = 0;
    int found = 0;
    if (!rows || !box || link == AMDT_NONE) return 0;
    for (i = 0; i < rows->run_count; ++i) {
        const amdt_textrun *r = &rows->runs[i];
        if (r->link != link) continue;
        if (!found) { box->first = r->row; box->x = r->x; }
        if (r->x < box->x) box->x = r->x;
        if (r->x + r->width > right) right = r->x + r->width;
        box->last = r->row;
        found = 1;
    }
    if (found) box->width = right - box->x;
    return found;
}

int amdt_textrows_anchor_row(const amdt_textrows *rows, uint32_t anchor, uint32_t *row)
{
    uint32_t i;
    if (!rows || !row) return 0;
    if (anchor == 0) { *row = 0; return 1; }
    for (i = 0; i < rows->run_count; ++i)
        if (rows->runs[i].block == anchor) { *row = rows->runs[i].row; return 1; }
    return 0;
}

uint32_t amdt_textrows_same_row(const amdt_textrows *before, uint32_t row, const amdt_textrows *after)
{
    uint32_t i, block = AMDT_NONE, start = 0, first = 0, count = 0;
    if (!before || !after) return 0;
    for (i = 0; i < before->run_count && before->runs[i].row <= row; ++i)
        if (before->runs[i].block != AMDT_NONE && before->runs[i].block != block) {
            block = before->runs[i].block; start = before->runs[i].row;
        }
    if (block == AMDT_NONE) return 0;
    for (i = 0; i < after->run_count; ++i)
        if (after->runs[i].block == block) {
            if (!count) first = after->runs[i].row;
            count = after->runs[i].row - first + 1;
        }
    if (!count) return 0;
    return first + (row - start < count ? row - start : count - 1);
}
