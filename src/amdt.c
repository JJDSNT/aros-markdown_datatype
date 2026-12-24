#include "amdt.h"
#include "md4c.h"
#include "entity.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

struct amdt_document {
    amdt_allocator a;
    char *source, *arena;
    size_t source_size, text_used, text_cap, count, node_cap;
    amdt_node *nodes;
};

typedef struct {
    amdt_document *doc;
    amdt_options opt;
    uint32_t *stack;
    size_t depth, stack_cap;
    size_t bom;
    amdt_status error;
    struct note *notes;     /* what leads to a footnote and back, in the order found */
    size_t note_count, note_cap;
    uint32_t *marks;        /* how many of each note were found; the ids begin at 1 */
    size_t mark_count, mark_cap;
} builder;

enum { NOTE_MARK, NOTE_BACK, NOTE_TEXT };
struct note { uint32_t id, mark, node; int what; };

static void *std_alloc(void *ctx, size_t n) { (void)ctx; return malloc(n); }
static void *std_resize(void *ctx, void *p, size_t n) { (void)ctx; return realloc(p, n); }
static void std_release(void *ctx, void *p) { (void)ctx; free(p); }

void amdt_options_init(amdt_options *o)
{
    if (!o) return;
    memset(o, 0, sizeof(*o));
    o->max_source_bytes = AMDT_UNLIMITED;
    o->max_nodes = AMDT_UNLIMITED;
    o->max_depth = 128u;
    o->max_text_bytes = AMDT_UNLIMITED;
}

void amdt_free(amdt_document *doc)
{
    amdt_allocator a;
    if (!doc) return;
    a = doc->a;
    if (doc->nodes) a.release(a.context, doc->nodes);
    if (doc->arena) a.release(a.context, doc->arena);
    if (doc->source) a.release(a.context, doc->source);
    a.release(a.context, doc);
}

uint32_t amdt_node_count(const amdt_document *doc) { return doc ? (uint32_t)doc->count : 0; }
const amdt_node *amdt_get_node(const amdt_document *doc, uint32_t i)
{
    return doc && i < doc->count ? &doc->nodes[i] : NULL;
}
amdt_view amdt_source(const amdt_document *doc)
{
    amdt_view v = {NULL, 0};
    if (doc) { v.data = doc->source; v.length = doc->source_size; }
    return v;
}
amdt_view amdt_string(const amdt_document *doc, amdt_slice s)
{
    amdt_view v = {NULL, 0};
    if (doc && (size_t)s.offset <= doc->text_used &&
        (size_t)s.length <= doc->text_used - s.offset) {
        v.data = s.length ? doc->arena + s.offset : "";
        v.length = s.length;
    }
    return v;
}
const char *amdt_status_name(amdt_status s)
{
    static const char *const names[] = {
        "ok", "invalid argument", "invalid UTF-8", "resource limit",
        "out of memory", "cancelled", "parser error", "render error"
    };
    return (unsigned)s < sizeof(names)/sizeof(*names) ? names[s] : "unknown status";
}
const char *amdt_kind_name(amdt_kind k)
{
    static const char *const names[] = {
        "document", "quote", "unordered_list", "ordered_list", "list_item",
        "rule", "heading", "code_block", "html_block", "paragraph",
        "table", "table_head", "table_body", "table_row", "table_header", "table_cell",
        "emphasis", "strong", "link", "image", "inline_code", "strike",
        "text", "code_text", "html_text", "soft_break", "hard_break"
    };
    return (unsigned)k < sizeof(names)/sizeof(*names) ? names[k] : "unknown";
}

static int fail(builder *b, amdt_status e)
{
    if (b->error == AMDT_OK) b->error = e;
    return 1;
}

static int cancelled(builder *b)
{
    if (b->error != AMDT_OK) return 1;
    return b->opt.cancel && b->opt.cancel(b->opt.cancel_context)
        ? fail(b, AMDT_CANCELLED) : 0;
}

/* Strict RFC 3629 scalar validation. Embedded NUL is valid UTF-8 and MD4C
 * explicitly emits replacement callbacks for it; the original bytes stay intact. */
static amdt_status validate_utf8(const unsigned char *s, size_t n, const amdt_options *o)
{
    size_t i = 0, next_poll = 0;
    while (i < n) {
        unsigned c, len, j, cp;
        if (i >= next_poll) {
            if (o->cancel && o->cancel(o->cancel_context)) return AMDT_CANCELLED;
            next_poll = i + (n - i < 4096u ? n - i : 4096u);
        }
        c = s[i];
        if (c < 0x80u) { i++; continue; }
        if (c >= 0xc2u && c <= 0xdfu) { len = 2; cp = c & 0x1fu; }
        else if (c >= 0xe0u && c <= 0xefu) { len = 3; cp = c & 0x0fu; }
        else if (c >= 0xf0u && c <= 0xf4u) { len = 4; cp = c & 0x07u; }
        else return AMDT_INVALID_UTF8;
        if (len > n - i) return AMDT_INVALID_UTF8;
        for (j = 1; j < len; j++) {
            c = s[i+j];
            if ((c & 0xc0u) != 0x80u) return AMDT_INVALID_UTF8;
            cp = (cp << 6) | (c & 0x3fu);
        }
        if ((len == 3 && cp < 0x800u) || (len == 4 && cp < 0x10000u) ||
            (cp >= 0xd800u && cp <= 0xdfffu) || cp > 0x10ffffu)
            return AMDT_INVALID_UTF8;
        i += len;
    }
    return AMDT_OK;
}

/* All builder allocations have checked sizes and configured capacity limits. */
static int reserve(builder *b, void **ptr, size_t *capacity, size_t need,
                   size_t limit, size_t elem)
{
    size_t cap;
    void *p;
    if (need > limit || need > SIZE_MAX / elem) return fail(b, AMDT_LIMIT);
    if (need <= *capacity) return 0;
    cap = *capacity ? *capacity : (limit < 16 ? limit : 16);
    while (cap < need) {
        if (cap > limit / 2) { cap = limit; break; }
        cap *= 2;
    }
    if (cap > SIZE_MAX / elem) cap = need;
    p = *ptr ? b->doc->a.resize(b->doc->a.context, *ptr, cap * elem)
             : b->doc->a.allocate(b->doc->a.context, cap * elem);
    if (!p) return fail(b, AMDT_OUT_OF_MEMORY);
    *ptr = p;
    *capacity = cap;
    return 0;
}

static int append_bytes(builder *b, const char *s, size_t n)
{
    amdt_document *d = b->doc;
    void *p = d->arena;
    if (n > (size_t)b->opt.max_text_bytes - d->text_used) return fail(b, AMDT_LIMIT);
    if (!n) return 0;
    if (!s) return fail(b, AMDT_PARSER_ERROR);
    if (reserve(b, &p, &d->text_cap, d->text_used + n, b->opt.max_text_bytes, 1))
        return 1;
    d->arena = p;
    memcpy(d->arena + d->text_used, s, n);
    d->text_used += n;
    return 0;
}

static amdt_slice slice_since(builder *b, size_t start)
{
    amdt_slice s;
    s.offset = (uint32_t)start;
    s.length = (uint32_t)(b->doc->text_used - start);
    return s;
}

static int append_scalar(builder *b, uint32_t cp)
{
    char s[4];
    size_t n;
    if (!cp || cp > 0x10ffffu || (cp >= 0xd800u && cp <= 0xdfffu)) cp = 0xfffdu;
    if (cp < 0x80u) { s[0] = (char)cp; n = 1; }
    else if (cp < 0x800u) {
        s[0] = (char)(0xc0u | (cp >> 6)); s[1] = (char)(0x80u | (cp & 63u)); n = 2;
    } else if (cp < 0x10000u) {
        s[0] = (char)(0xe0u | (cp >> 12)); s[1] = (char)(0x80u | ((cp >> 6) & 63u));
        s[2] = (char)(0x80u | (cp & 63u)); n = 3;
    } else {
        s[0] = (char)(0xf0u | (cp >> 18)); s[1] = (char)(0x80u | ((cp >> 12) & 63u));
        s[2] = (char)(0x80u | ((cp >> 6) & 63u)); s[3] = (char)(0x80u | (cp & 63u)); n = 4;
    }
    return append_bytes(b, s, n);
}

static int decode_entity(builder *b, const char *s, size_t n)
{
    const ENTITY *entity;
    if (n > 3 && s[0] == '&' && s[1] == '#' && s[n-1] == ';') {
        size_t i = 2;
        uint32_t cp = 0, base = 10, digit;
        if (s[i] == 'x' || s[i] == 'X') { base = 16; i++; }
        if (i == n-1) return append_bytes(b, s, n);
        for (; i < n-1; i++) {
            unsigned char c = (unsigned char)s[i];
            if (c >= '0' && c <= '9') digit = c - '0';
            else if (base == 16 && c >= 'a' && c <= 'f') digit = c - 'a' + 10;
            else if (base == 16 && c >= 'A' && c <= 'F') digit = c - 'A' + 10;
            else return append_bytes(b, s, n);
            if (cp > (0x10ffffu - digit) / base) return append_scalar(b, 0xfffdu);
            cp = cp * base + digit;
        }
        return append_scalar(b, cp);
    }
    entity = entity_lookup(s, n);
    if (!entity) return append_bytes(b, s, n);
    if (append_scalar(b, entity->codepoints[0])) return 1;
    return entity->codepoints[1] ? append_scalar(b, entity->codepoints[1]) : 0;
}

static int append_typed(builder *b, MD_TEXTTYPE type, const char *s, size_t n)
{
    switch (type) {
        case MD_TEXT_NULLCHAR: return append_scalar(b, 0xfffdu);
        case MD_TEXT_ENTITY: return decode_entity(b, s, n);
        case MD_TEXT_NORMAL: case MD_TEXT_CODE: case MD_TEXT_HTML:
            return append_bytes(b, s, n);
        default: return fail(b, AMDT_PARSER_ERROR);
    }
}

static int attribute(builder *b, const MD_ATTRIBUTE *a, amdt_slice *out)
{
    size_t start = b->doc->text_used, i = 0, off = 0, next;
    if (a->size && (!a->text || !a->substr_offsets || !a->substr_types))
        return fail(b, AMDT_PARSER_ERROR);
    while (off < a->size) {
        if (a->substr_offsets[i] != off) return fail(b, AMDT_PARSER_ERROR);
        next = a->substr_offsets[i+1];
        if (next <= off || next > a->size) return fail(b, AMDT_PARSER_ERROR);
        if (append_typed(b, a->substr_types[i], a->text + off, next - off)) return 1;
        off = next;
        i++;
    }
    *out = slice_since(b, start);
    return 0;
}

static int add_node(builder *b, amdt_kind kind, uint32_t *index)
{
    amdt_document *d = b->doc;
    uint32_t parent = b->depth ? b->stack[b->depth-1] : AMDT_NONE;
    void *p = d->nodes;
    amdt_node *node;
    if (d->count >= b->opt.max_nodes || d->count >= AMDT_NONE)
        return fail(b, AMDT_LIMIT);
    if (!b->depth && (d->count || kind != AMDT_DOCUMENT)) return fail(b, AMDT_PARSER_ERROR);
    if (reserve(b, &p, &d->node_cap, d->count + 1, b->opt.max_nodes, sizeof(*node))) return 1;
    d->nodes = p;
    *index = (uint32_t)d->count++;
    node = &d->nodes[*index];
    memset(node, 0, sizeof(*node));
    node->kind = kind;
    node->parent = parent;
    node->first_child = node->last_child = node->next_sibling = node->task_source_offset = node->leads_to = AMDT_NONE;
    if (parent != AMDT_NONE) {
        amdt_node *par = &d->nodes[parent];
        if (par->last_child == AMDT_NONE) par->first_child = *index;
        else d->nodes[par->last_child].next_sibling = *index;
        par->last_child = *index;
    }
    return 0;
}

static int open_node(builder *b, amdt_kind kind, uint32_t *i)
{
    void *p = b->stack;
    if (cancelled(b)) return 1;
    if (b->depth >= b->opt.max_depth) return fail(b, AMDT_LIMIT);
    if (reserve(b, &p, &b->stack_cap, b->depth + 1, b->opt.max_depth, sizeof(*b->stack))) return 1;
    b->stack = p;
    if (add_node(b, kind, i)) return 1;
    b->stack[b->depth++] = *i;
    return 0;
}
static int close_node(builder *b, amdt_kind kind)
{
    if (cancelled(b)) return 1;
    if (!b->depth || b->doc->nodes[b->stack[b->depth-1]].kind != kind)
        return fail(b, AMDT_PARSER_ERROR);
    b->depth--;
    return 0;
}

static int block_kind(MD_BLOCKTYPE t, amdt_kind *k)
{
    switch (t) {
    case MD_BLOCK_DOC: *k=AMDT_DOCUMENT; break;
    case MD_BLOCK_QUOTE: *k=AMDT_QUOTE; break;
    case MD_BLOCK_UL: *k=AMDT_UNORDERED_LIST; break;
    case MD_BLOCK_OL: *k=AMDT_ORDERED_LIST; break;
    case MD_BLOCK_LI: *k=AMDT_LIST_ITEM; break;
    case MD_BLOCK_HR: *k=AMDT_RULE; break;
    case MD_BLOCK_H: *k=AMDT_HEADING; break;
    case MD_BLOCK_CODE: *k=AMDT_CODE_BLOCK; break;
    case MD_BLOCK_HTML: *k=AMDT_HTML_BLOCK; break;
    case MD_BLOCK_P: *k=AMDT_PARAGRAPH; break;
    case MD_BLOCK_TABLE: *k=AMDT_TABLE; break;
    case MD_BLOCK_THEAD: *k=AMDT_TABLE_HEAD; break;
    case MD_BLOCK_TBODY: *k=AMDT_TABLE_BODY; break;
    case MD_BLOCK_TR: *k=AMDT_TABLE_ROW; break;
    case MD_BLOCK_TH: *k=AMDT_TABLE_HEADER; break;
    case MD_BLOCK_TD: *k=AMDT_TABLE_CELL; break;
    case MD_BLOCK_FOOTNOTE_DEF_SECTION: *k=AMDT_ORDERED_LIST; break;
    case MD_BLOCK_FOOTNOTE_DEF: *k=AMDT_LIST_ITEM; break;
    default: return 0;
    }
    return 1;
}

static int span_kind(MD_SPANTYPE t, amdt_kind *k)
{
    switch (t) {
    case MD_SPAN_EM: *k=AMDT_EMPHASIS; break;
    case MD_SPAN_STRONG: *k=AMDT_STRONG; break;
    case MD_SPAN_A: *k=AMDT_LINK; break;
    case MD_SPAN_IMG: *k=AMDT_IMAGE; break;
    case MD_SPAN_CODE: *k=AMDT_INLINE_CODE; break;
    case MD_SPAN_DEL: *k=AMDT_STRIKE; break;
    case MD_SPAN_FOOTNOTE_REF: *k=AMDT_LINK; break;
    default: return 0;
    }
    return 1;
}

static int enter_block(MD_BLOCKTYPE t, void *detail, void *userdata)
{
    builder *b = userdata;
    amdt_kind k;
    uint32_t i;
    amdt_node *n;
    if (!block_kind(t, &k)) return fail(b, AMDT_PARSER_ERROR);
    if (t == MD_BLOCK_FOOTNOTE_DEF_SECTION && add_node(b, AMDT_RULE, &i)) return 1;
    if (open_node(b, k, &i)) return 1;
    n = &b->doc->nodes[i];
    switch (t) {
    case MD_BLOCK_UL: {
        const MD_BLOCK_UL_DETAIL *v = detail;
        n->tight = !!v->is_tight; n->marker = (unsigned char)v->mark; break;
    }
    case MD_BLOCK_OL: {
        const MD_BLOCK_OL_DETAIL *v = detail;
        n->ordered_start = v->start; n->tight = !!v->is_tight;
        n->marker = (unsigned char)v->mark_delimiter; break;
    }
    case MD_BLOCK_LI: {
        const MD_BLOCK_LI_DETAIL *v = detail;
        if (v->is_task) {
            if ((size_t)v->task_mark_offset >= b->doc->source_size - b->bom)
                return fail(b, AMDT_PARSER_ERROR);
            n->task = v->task_mark == ' ' ? AMDT_TASK_OPEN : AMDT_TASK_CHECKED;
            n->task_source_offset = (uint32_t)(v->task_mark_offset + b->bom);
        }
        break;
    }
    case MD_BLOCK_FOOTNOTE_DEF_SECTION: n->ordered_start = 1; n->marker = '.'; n->tight = 1; break;
    case MD_BLOCK_H: n->heading_level = ((const MD_BLOCK_H_DETAIL *)detail)->level; break;
    case MD_BLOCK_CODE: {
        const MD_BLOCK_CODE_DETAIL *v = detail;
        n->marker = (unsigned char)v->fence_char;
        if (attribute(b, &v->lang, &n->target) || attribute(b, &v->info, &n->info)) return 1;
        break;
    }
    case MD_BLOCK_TABLE: {
        const MD_BLOCK_TABLE_DETAIL *v = detail;
        n->table_columns = v->col_count; n->head_rows = v->head_row_count; n->body_rows = v->body_row_count;
        break;
    }
    case MD_BLOCK_TH: case MD_BLOCK_TD:
        switch (((const MD_BLOCK_TD_DETAIL *)detail)->align) {
        case MD_ALIGN_DEFAULT: n->alignment = AMDT_ALIGN_DEFAULT; break;
        case MD_ALIGN_LEFT: n->alignment = AMDT_ALIGN_LEFT; break;
        case MD_ALIGN_CENTER: n->alignment = AMDT_ALIGN_CENTER; break;
        case MD_ALIGN_RIGHT: n->alignment = AMDT_ALIGN_RIGHT; break;
        default: return fail(b, AMDT_PARSER_ERROR);
        }
        break;
    default: break;
    }
    return 0;
}

static int on_text(MD_TEXTTYPE t, const MD_CHAR *text, MD_SIZE size, void *userdata);

static int add_note(builder *b, uint32_t id, uint32_t mark, uint32_t node, int what)
{
    void *p = b->notes;
    struct note *n;
    if (reserve(b, &p, &b->note_cap, b->note_count + 1, AMDT_NONE, sizeof(*n))) return 1;
    b->notes = p; n = &b->notes[b->note_count++];
    n->id = id; n->mark = mark; n->node = node; n->what = what;
    return 0;
}

/* A LINK "[number]" or "^", "^2" and so on; the link stays open for a mark, as
 * MD4C closes it. */
static int note_link(builder *b, const MD_ATTRIBUTE *label, uint32_t id, uint32_t mark, int what)
{
    char text[16];
    uint32_t i, number = what == NOTE_MARK ? id : mark;
    size_t n = sizeof(text), start;
    if (open_node(b, AMDT_LINK, &i) || add_note(b, id, mark, i, what)) return 1;
    b->doc->nodes[i].footnote = 1;
    start = b->doc->text_used;
    if (append_bytes(b, "[^", 2) || attribute(b, label, &b->doc->nodes[i].target) || append_bytes(b, "]", 1)) return 1;
    b->doc->nodes[i].target = slice_since(b, start);
    if (what == NOTE_MARK) text[--n] = ']';
    if (what == NOTE_MARK || mark > 1) do text[--n] = (char)('0' + number % 10); while (number /= 10);
    text[--n] = what == NOTE_MARK ? '[' : '^';
    return on_text(MD_TEXT_NORMAL, text + n, (MD_SIZE)(sizeof(text) - n), b);
}

/* Counted here, as MD4C counts what is in a table more than once. */
static int count_mark(builder *b, uint32_t id, uint32_t *mark)
{
    void *p = b->marks;
    if (reserve(b, &p, &b->mark_cap, (size_t)id + 1, AMDT_NONE, sizeof(*b->marks))) return 1;
    b->marks = p;
    while (b->mark_count <= id) b->marks[b->mark_count++] = 0;
    *mark = ++b->marks[id];
    return 0;
}

/* The ways back, at the end of a note. MD4C 0.6.0 reads a note as text without
 * blocks, so its item is like one of a tight list. */
static int end_note(builder *b, const MD_BLOCK_FOOTNOTE_DEF_DETAIL *v)
{
    uint32_t item = b->stack[b->depth-1], i;
    uint32_t count = v->id < b->mark_count ? b->marks[v->id] : 0;
    if (add_note(b, v->id, 0, item, NOTE_TEXT)) return 1;
    for (i = 1; i <= count; i++) {
        if (b->doc->nodes[item].last_child != AMDT_NONE && on_text(MD_TEXT_NORMAL, " ", 1, b)) return 1;
        if (note_link(b, &v->label, v->id, i, NOTE_BACK) || close_node(b, AMDT_LINK)) return 1;
    }
    return 0;
}

/* Tells each mark the item of its note, and each way back the block of its mark,
 * or in a tight list the item, or in a table the row. In time proportional to the document. */
static int join_notes(builder *b)
{
    amdt_document *d = b->doc;
    uint32_t *first, *node, count = 0, i, k, total;
    size_t bytes;
    for (i = 0; i < b->note_count; i++) if (b->notes[i].id > count) count = b->notes[i].id;
    if (!count) return 0;
    if (count >= AMDT_NONE - 2 || (size_t)count + 2 > (SIZE_MAX / sizeof(*first) - b->note_count) / 2) return fail(b, AMDT_LIMIT);
    /* first[id]: where the marks of a note begin in node[]; then the notes */
    bytes = (2 * ((size_t)count + 2) + b->note_count) * sizeof(*first);
    if (!(first = d->a.allocate(d->a.context, bytes))) return fail(b, AMDT_OUT_OF_MEMORY);
    memset(first, 0, bytes);
    node = first + count + 2;
    for (i = 0; i < b->note_count; i++) if (b->notes[i].what == NOTE_MARK) first[b->notes[i].id + 1]++;
    for (i = 1; i < count + 2; i++) first[i] += first[i-1];
    total = first[count + 1];
    for (i = 0; i < b->note_count; i++) {
        const struct note *n = &b->notes[i];
        if (n->what == NOTE_MARK) node[first[n->id] + n->mark - 1] = n->node;
        else if (n->what == NOTE_TEXT) node[total + n->id] = n->node;
    }
    for (i = 0; i < b->note_count; i++) {
        const struct note *n = &b->notes[i];
        if (n->what == NOTE_MARK) { k = node[total + n->id]; d->nodes[n->node].leads_to = k ? k : AMDT_NONE; }
        else if (n->what == NOTE_BACK) {
            k = d->nodes[node[first[n->id] + n->mark - 1]].parent;
            while (k != AMDT_NONE && d->nodes[k].kind >= AMDT_TABLE_HEADER) k = d->nodes[k].parent; /* also out of a cell */
            d->nodes[n->node].leads_to = k;
        }
    }
    d->a.release(d->a.context, first);
    return 0;
}

static int leave_block(MD_BLOCKTYPE t, void *detail, void *userdata)
{
    builder *b = userdata;
    amdt_kind k;
    if (!block_kind(t, &k)) return fail(b, AMDT_PARSER_ERROR);
    if (t == MD_BLOCK_FOOTNOTE_DEF && end_note(b, detail)) return 1;
    return close_node(b, k);
}

static int enter_span(MD_SPANTYPE t, void *detail, void *userdata)
{
    builder *b = userdata;
    amdt_kind k;
    uint32_t i;
    amdt_node *n;
    if (!span_kind(t, &k)) return fail(b, AMDT_PARSER_ERROR);
    if (t == MD_SPAN_FOOTNOTE_REF) {
        const MD_SPAN_FOOTNOTE_REF_DETAIL *v = detail;
        uint32_t mark;
        return count_mark(b, v->id, &mark) || note_link(b, &v->label, v->id, mark, NOTE_MARK);
    }
    if (open_node(b, k, &i)) return 1;
    n = &b->doc->nodes[i];
    if (t == MD_SPAN_A) {
        const MD_SPAN_A_DETAIL *v = detail;
        n->autolink = !!v->is_autolink;
        return attribute(b, &v->href, &n->target) || attribute(b, &v->title, &n->title);
    }
    if (t == MD_SPAN_IMG) {
        const MD_SPAN_IMG_DETAIL *v = detail;
        return attribute(b, &v->src, &n->target) || attribute(b, &v->title, &n->title);
    }
    return 0;
}
/* GFM table cells remove the escape of an embedded pipe before inline
 * parsing, including inside code spans. MD4C retains that escape in
 * MD_TEXT_CODE. Normalize only the final coalesced code leaf inside a cell;
 * ordinary code, HTML, other backslashes and the original source stay intact.
 * No other parser grammar changes are attempted here. */
static int normalize_table_code(builder *b)
{
    amdt_document *d=b->doc;
    uint32_t id,ancestor,leaf;
    amdt_node *span,*text;
    size_t read,write,end;
    if (!b->opt.gfm || !b->depth) return 0;
    id=b->stack[b->depth-1];
    span=&d->nodes[id];
    if (span->kind!=AMDT_INLINE_CODE) return fail(b,AMDT_PARSER_ERROR);
    for (ancestor=span->parent;ancestor!=AMDT_NONE;ancestor=d->nodes[ancestor].parent) {
        amdt_kind kind=d->nodes[ancestor].kind;
        if (kind==AMDT_TABLE_CELL || kind==AMDT_TABLE_HEADER) break;
    }
    if (ancestor==AMDT_NONE || span->first_child==AMDT_NONE) return 0;
    leaf=span->first_child;
    text=&d->nodes[leaf];
    /* The code span emits a single coalesced text leaf at the arena tail.
     * Check the invariant before compacting any bytes. */
    if (span->last_child!=leaf || text->kind!=AMDT_CODE_TEXT ||
        (size_t)text->text.offset+text->text.length!=d->text_used)
        return fail(b,AMDT_PARSER_ERROR);
    end=d->text_used;
    write=text->text.offset;
    for(read=write;read<end;++read) {
        if (!(read&4095u) && cancelled(b)) return 1;
        if (d->arena[read]=='\\' && read+1<end && d->arena[read+1]=='|') ++read;
        d->arena[write++]=d->arena[read];
    }
    text->text.length=(uint32_t)(write-text->text.offset);
    d->text_used=write;
    return 0;
}

static int leave_span(MD_SPANTYPE t, void *detail, void *userdata)
{
    builder *b = userdata;
    amdt_kind k;
    (void)detail;
    if (!span_kind(t, &k)) return fail(b, AMDT_PARSER_ERROR);
    if (k==AMDT_INLINE_CODE && normalize_table_code(b)) return 1;
    return close_node(b, k);
}

static int on_text(MD_TEXTTYPE t, const MD_CHAR *text, MD_SIZE size, void *userdata)
{
    builder *b = userdata;
    amdt_kind k;
    uint32_t i, parent, prev;
    size_t start;
    if (cancelled(b)) return 1;
    if (!b->depth) return fail(b, AMDT_PARSER_ERROR);
    if (t == MD_TEXT_BR || t == MD_TEXT_SOFTBR)
        return add_node(b, t == MD_TEXT_BR ? AMDT_HARD_BREAK : AMDT_SOFT_BREAK, &i);
    switch (t) {
    case MD_TEXT_NORMAL: case MD_TEXT_ENTITY: case MD_TEXT_NULLCHAR: k = AMDT_TEXT; break;
    case MD_TEXT_CODE: k = AMDT_CODE_TEXT; break;
    case MD_TEXT_HTML: k = AMDT_HTML_TEXT; break;
    default: return fail(b, AMDT_PARSER_ERROR);
    }
    parent = b->stack[b->depth-1];
    /* The NULLCHAR callback may occur in verbatim blocks and spans too. */
    if (t == MD_TEXT_NULLCHAR) {
        amdt_kind pk = b->doc->nodes[parent].kind;
        if (pk == AMDT_CODE_BLOCK || pk == AMDT_INLINE_CODE) k = AMDT_CODE_TEXT;
        else if (pk == AMDT_HTML_BLOCK) k = AMDT_HTML_TEXT;
    }
    start = b->doc->text_used;
    if (append_typed(b, t, text, size)) return 1;
    if (b->doc->text_used == start) return 0;
    prev = b->doc->nodes[parent].last_child;
    /* Coalesce adjacent same-kind text; never cross span or break boundaries. */
    if (prev != AMDT_NONE && b->doc->nodes[prev].kind == k) {
        amdt_slice *s = &b->doc->nodes[prev].text;
        if ((size_t)s->offset + s->length == start) {
            s->length = (uint32_t)(b->doc->text_used - s->offset);
            return 0;
        }
    }
    if (add_node(b, k, &i)) return 1;
    b->doc->nodes[i].text = slice_since(b, start);
    return 0;
}

amdt_status amdt_parse(const void *bytes, size_t length,
                       const amdt_options *options, amdt_document **out)
{
    amdt_options opt;
    amdt_status status;
    builder b;
    MD_PARSER p;
    amdt_document *d;
    int rc;
    if (!out) return AMDT_INVALID_ARGUMENT;
    *out = NULL;
    amdt_options_init(&opt);
    if (options) opt = *options;
    if ((!bytes && length) || !opt.max_nodes || !opt.max_depth ||
        (opt.gfm != 0 && opt.gfm != 1) || (opt.footnotes != 0 && opt.footnotes != 1) ||
        ((opt.allocator.allocate || opt.allocator.resize || opt.allocator.release) &&
         (!opt.allocator.allocate || !opt.allocator.resize || !opt.allocator.release)))
        return AMDT_INVALID_ARGUMENT;
    if (length > opt.max_source_bytes || length > UINT_MAX ||
        length >= UINT32_MAX || length == SIZE_MAX) return AMDT_LIMIT;
    if (opt.cancel && opt.cancel(opt.cancel_context)) return AMDT_CANCELLED;
    status = validate_utf8(bytes, length, &opt);
    if (status != AMDT_OK) return status;
    if (!opt.allocator.allocate) {
        opt.allocator.allocate = std_alloc;
        opt.allocator.resize = std_resize;
        opt.allocator.release = std_release;
    }
    d = opt.allocator.allocate(opt.allocator.context, sizeof(*d));
    if (!d) return AMDT_OUT_OF_MEMORY;
    memset(d, 0, sizeof(*d));
    d->a = opt.allocator;
    d->source = d->a.allocate(d->a.context, length + 1);
    if (!d->source) { amdt_free(d); return AMDT_OUT_OF_MEMORY; }
    if (length) memcpy(d->source, bytes, length);
    d->source[length] = 0; /* sentinel for our convenience, not part of source */
    d->source_size = length;
    memset(&b, 0, sizeof(b));
    b.doc = d;
    b.opt = opt;
    if (length >= 3 && !memcmp(d->source, "\xef\xbb\xbf", 3)) b.bom = 3;
    memset(&p, 0, sizeof(p));
    /* Keep HTML grammar but record raw HTML as inert semantic text. No renderer,
       command execution, resource fetching, or interpretation of link targets. */
    p.flags = opt.gfm ? MD_FLAG_TABLES | MD_FLAG_STRIKETHROUGH | MD_FLAG_TASKLISTS |
                        MD_FLAG_PERMISSIVEAUTOLINKS : 0;
    if (opt.footnotes) p.flags |= MD_FLAG_FOOTNOTES;
    p.enter_block = enter_block; p.leave_block = leave_block;
    p.enter_span = enter_span; p.leave_span = leave_span; p.text = on_text;
    rc = md_parse(d->source + b.bom, (MD_SIZE)(length - b.bom), &p, &b);
    if (b.error == AMDT_OK && rc == 0 && b.note_count) join_notes(&b);
    if (b.notes) d->a.release(d->a.context, b.notes);
    if (b.marks) d->a.release(d->a.context, b.marks);
    if (b.stack) d->a.release(d->a.context, b.stack);
    if (b.error != AMDT_OK || rc != 0 || b.depth || !d->count ||
        d->nodes[0].kind != AMDT_DOCUMENT) {
        status = b.error != AMDT_OK ? b.error : AMDT_PARSER_ERROR;
        amdt_free(d);
        return status;
    }
    *out = d;
    return AMDT_OK;
}
