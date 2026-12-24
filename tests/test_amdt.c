#include "amdt.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)
#define RUN(f) do { f(); puts("PASS " #f); count++; } while (0)

static int eq(amdt_view a, const char *s)
{
    size_t n = strlen(s);
    return a.data && a.length == n && !memcmp(a.data, s, n);
}

static void invariants(const amdt_document *d)
{
    uint32_t n = amdt_node_count(d), i, child, seen, last, linked = 0;
    CHECK(n > 0);
    CHECK(amdt_get_node(d, 0)->kind == AMDT_DOCUMENT);
    CHECK(amdt_get_node(d, 0)->parent == AMDT_NONE);
    CHECK(amdt_get_node(d, n) == NULL);
    for (i = 0; i < n; i++) {
        const amdt_node *m = amdt_get_node(d, i);
        CHECK(i == 0 || m->parent < i);
        CHECK(m->next_sibling == AMDT_NONE || (m->next_sibling > i && m->next_sibling < n));
        CHECK(amdt_string(d, m->text).data);
        CHECK(amdt_string(d, m->target).data);
        CHECK(amdt_string(d, m->title).data);
        CHECK(amdt_string(d, m->info).data);
        seen = 0; last = AMDT_NONE;
        for (child = m->first_child; child != AMDT_NONE;
             child = amdt_get_node(d, child)->next_sibling) {
            CHECK(child > i && child < n && seen++ < n);
            CHECK(amdt_get_node(d, child)->parent == i);
            last = child;
            linked++;
        }
        CHECK(last == m->last_child);
    }
    CHECK(linked == n-1);
}

static amdt_document *parse(const char *s, int gfm)
{
    amdt_document *d = NULL;
    amdt_options o;
    amdt_options_init(&o); o.gfm = gfm;
    CHECK(amdt_parse(s, strlen(s), &o, &d) == AMDT_OK);
    CHECK(d && eq(amdt_source(d), s));
    invariants(d);
    return d;
}
static const amdt_node *nth(const amdt_document *d, amdt_kind k, unsigned n)
{
    uint32_t i;
    for (i = 0; i < amdt_node_count(d); i++) {
        const amdt_node *node = amdt_get_node(d, i);
        if (node->kind == k && !n--) return node;
    }
    return NULL;
}
static const amdt_node *need(const amdt_document *d, amdt_kind k, unsigned n)
{
    const amdt_node *node = nth(d, k, n);
    CHECK(node);
    return node;
}
static amdt_view child_text(const amdt_document *d, const amdt_node *p)
{
    const amdt_node *n = amdt_get_node(d, p->first_child);
    CHECK(n && (n->kind == AMDT_TEXT || n->kind == AMDT_CODE_TEXT || n->kind == AMDT_HTML_TEXT));
    return amdt_string(d, n->text);
}

static void empty(void)
{
    amdt_document *d = NULL;
    CHECK(amdt_parse(NULL, 0, NULL, &d) == AMDT_OK);
    CHECK(amdt_node_count(d) == 1);
    CHECK(amdt_source(d).length == 0);
    invariants(d);
    amdt_free(d);
}
static void headings_emphasis(void)
{
    amdt_document *d = parse("# Ação\n\n> **forte** e *itálico*\n\n---\n", 0);
    const amdt_node *h = need(d, AMDT_HEADING, 0);
    CHECK(h->heading_level == 1 && eq(child_text(d, h), "Ação"));
    CHECK(eq(child_text(d, need(d, AMDT_STRONG, 0)), "forte"));
    CHECK(eq(child_text(d, need(d, AMDT_EMPHASIS, 0)), "itálico"));
    CHECK(nth(d, AMDT_RULE, 0));
    CHECK(amdt_get_node(d, need(d, AMDT_STRONG, 0)->parent)->kind == AMDT_PARAGRAPH);
    amdt_free(d);
}
static void setext_and_nested_lists(void)
{
    amdt_document *d = parse("Title\n-----\n\n3. first\n   - **nested**\n4. second\n", 0);
    CHECK(need(d, AMDT_HEADING, 0)->heading_level == 2);
    CHECK(need(d, AMDT_ORDERED_LIST, 0)->ordered_start == 3);
    CHECK(need(d, AMDT_UNORDERED_LIST, 0)->marker == '-');
    CHECK(amdt_get_node(d, need(d, AMDT_UNORDERED_LIST, 0)->parent)->kind == AMDT_LIST_ITEM);
    amdt_free(d);
}
static void tasks_and_bom(void)
{
    const char *input = "\xef\xbb\xbf" "- [x] feito\n- [ ] pendente\n";
    amdt_document *d = parse(input, 1);
    const amdt_node *t = need(d, AMDT_LIST_ITEM, 0);
    const amdt_node *u = need(d, AMDT_LIST_ITEM, 1);
    CHECK(t->task == AMDT_TASK_CHECKED && u->task == AMDT_TASK_OPEN);
    CHECK(input[t->task_source_offset] == 'x' && input[u->task_source_offset] == ' ');
    CHECK(t->task_source_offset == 6);
    CHECK(eq(child_text(d, t), "feito"));
    amdt_free(d);
    d = parse(input, 0);
    CHECK(need(d, AMDT_LIST_ITEM, 0)->task == AMDT_NOT_TASK);
    amdt_free(d);
}
static void table_and_strike(void)
{
    const char *input = "| a | b | c |\n| :--- | :---: | ---: |\n| x | ~~y~~ | z |\n";
    amdt_document *d = parse(input, 1);
    const amdt_node *t = need(d, AMDT_TABLE, 0);
    CHECK(t->table_columns == 3 && t->head_rows == 1 && t->body_rows == 1);
    CHECK(need(d, AMDT_TABLE_CELL, 0)->alignment == AMDT_ALIGN_LEFT);
    CHECK(need(d, AMDT_TABLE_CELL, 1)->alignment == AMDT_ALIGN_CENTER);
    CHECK(need(d, AMDT_TABLE_CELL, 2)->alignment == AMDT_ALIGN_RIGHT);
    CHECK(eq(child_text(d, need(d, AMDT_STRIKE, 0)), "y"));
    amdt_free(d);
    d = parse(input, 0);
    CHECK(!nth(d, AMDT_TABLE, 0) && !nth(d, AMDT_STRIKE, 0));
    amdt_free(d);
}
static void table_code_pipe_escape(void)
{
    const char *input="| f\\|oo | `a\\|b` |\n| --- | --- |\n"
                      "| `b\\|c\\_d` | **`é\\|x`** |\n\n"
                      "outside `a\\|b`\n\n```c\na\\|b\n```\n";
    amdt_document *d=parse(input,1);
    CHECK(eq(child_text(d,need(d,AMDT_TABLE_HEADER,0)),"f|oo"));
    CHECK(eq(child_text(d,need(d,AMDT_INLINE_CODE,0)),"a|b"));
    CHECK(eq(child_text(d,need(d,AMDT_INLINE_CODE,1)),"b|c\\_d"));
    CHECK(eq(child_text(d,need(d,AMDT_INLINE_CODE,2)),"é|x"));
    CHECK(eq(child_text(d,need(d,AMDT_INLINE_CODE,3)),"a\\|b"));
    CHECK(eq(child_text(d,need(d,AMDT_CODE_BLOCK,0)),"a\\|b\n"));
    CHECK(eq(amdt_source(d),input));
    amdt_free(d);
    d=parse(input,0);
    CHECK(!nth(d,AMDT_TABLE,0));
    CHECK(eq(child_text(d,need(d,AMDT_INLINE_CODE,0)),"a\\|b"));
    amdt_free(d);
}
static void links_and_images(void)
{
    amdt_document *d = parse("[label](https://example.org/?a=1&amp;b=2 'A &copy;') "
                             "![*alt*](pic.png 'T') <https://example.org/>", 1);
    const amdt_node *l = need(d, AMDT_LINK, 0), *im = need(d, AMDT_IMAGE, 0);
    CHECK(eq(amdt_string(d, l->target), "https://example.org/?a=1&b=2"));
    CHECK(eq(amdt_string(d, l->title), "A ©"));
    CHECK(eq(child_text(d, l), "label"));
    CHECK(eq(amdt_string(d, im->target), "pic.png"));
    CHECK(eq(amdt_string(d, im->title), "T"));
    CHECK(amdt_get_node(d, im->first_child)->kind == AMDT_EMPHASIS);
    CHECK(need(d, AMDT_LINK, 1)->autolink);
    amdt_free(d);
}
static void reference_link_and_extensions(void)
{
    amdt_document *d = parse("[link][ref]\n\n[ref]: /path \"title\"\n\n[^x]\n\n[^x]: foot\n", 1);
    CHECK(eq(amdt_string(d, need(d, AMDT_LINK, 0)->target), "/path"));
    CHECK(eq(amdt_string(d, need(d, AMDT_LINK, 0)->title), "title"));
    /* MD4C's broader GITHUB flags do not get enabled by our selected profile. */
    amdt_free(d);
}
static void entities(void)
{
    amdt_document *d = parse("&copy; &#169; &#x1F600; &NotEqualTilde; &#0; &#xD800; &#x110000; &nonesuch;\n", 0);
    CHECK(eq(amdt_string(d, need(d, AMDT_TEXT, 0)->text),
             "© © 😀 ≂̸ � � � &nonesuch;"));
    amdt_free(d);
}
static void code_and_breaks(void)
{
    amdt_document *d = parse("a\nb  \nc `a &amp;`\n\n```c extra\n&copy;\n```\n", 0);
    const amdt_node *code = need(d, AMDT_CODE_BLOCK, 0);
    CHECK(nth(d, AMDT_SOFT_BREAK, 0) && nth(d, AMDT_HARD_BREAK, 0));
    CHECK(eq(child_text(d, need(d, AMDT_INLINE_CODE, 0)), "a &amp;"));
    CHECK(eq(amdt_string(d, code->target), "c"));
    CHECK(eq(amdt_string(d, code->info), "c extra"));
    CHECK(eq(child_text(d, code), "&copy;\n"));
    CHECK(code->marker == '`');
    amdt_free(d);
}
static void fenced_code_variants(void)
{
    const char *src="~~~c extra\n```\n~~\n~~~\n\n```python\n~~~\n```\n";
    int gfm;
    for(gfm=0;gfm<=1;++gfm) {
        amdt_document *d=parse(src,gfm);
        const amdt_node *a=need(d,AMDT_CODE_BLOCK,0),*b=need(d,AMDT_CODE_BLOCK,1);
        CHECK(a->marker=='~' && b->marker=='`' && !nth(d,AMDT_CODE_BLOCK,2));
        CHECK(eq(amdt_string(d,a->target),"c") && eq(amdt_string(d,a->info),"c extra"));
        CHECK(eq(amdt_string(d,b->target),"python"));
        CHECK(eq(child_text(d,a),"```\n~~\n") && eq(child_text(d,b),"~~~\n"));
        amdt_free(d);
        d=parse("~~~~text\n~~~\n~~~~~\n",gfm);
        a=need(d,AMDT_CODE_BLOCK,0);
        CHECK(a->marker=='~' && eq(child_text(d,a),"~~~\n")); amdt_free(d);
        d=parse("  ~~~c\n  one\n    two\n  ~~~\n",gfm);
        CHECK(eq(child_text(d,need(d,AMDT_CODE_BLOCK,0)),"one\n  two\n")); amdt_free(d);
    }
}
static void fence_eof_indent_and_quotes(void)
{
    amdt_document *d=parse("~~~java\nline\n",1);
    CHECK(eq(child_text(d,need(d,AMDT_CODE_BLOCK,0)),"line\n"));
    amdt_free(d);
    d=parse("    indented\n",1);
    CHECK(!need(d,AMDT_CODE_BLOCK,0)->marker &&
          eq(child_text(d,need(d,AMDT_CODE_BLOCK,0)),"indented\n"));
    amdt_free(d);
    d=parse("'''\nplain\n'''\n\n‘’’\nplain\n‘’’\n",1);
    CHECK(!nth(d,AMDT_CODE_BLOCK,0) && nth(d,AMDT_PARAGRAPH,1));
    amdt_free(d);
    d=parse("~~~c\nA\tB\n~~~\n",1);
    CHECK(eq(child_text(d,need(d,AMDT_CODE_BLOCK,0)),"A\tB\n"));
    amdt_free(d);
}
static void html_inert(void)
{
    amdt_document *d = parse("<script>example()</script>\n\ntext <b>literal</b>\n", 0);
    CHECK(eq(child_text(d, need(d, AMDT_HTML_BLOCK, 0)), "<script>example()</script>\n"));
    CHECK(eq(amdt_string(d, need(d, AMDT_HTML_TEXT, 1)->text), "<b>"));
    CHECK(!nth(d, AMDT_STRONG, 0));
    amdt_free(d);
}
static void preserve_source(void)
{
    char source[] = "# a\0b";
    amdt_document *d = NULL;
    CHECK(amdt_parse(source, sizeof(source)-1, NULL, &d) == AMDT_OK);
    memset(source, 0, sizeof(source));
    CHECK(amdt_source(d).length == 5);
    CHECK(memcmp(amdt_source(d).data, "# a\0b", 5) == 0);
    CHECK(eq(child_text(d, need(d, AMDT_HEADING, 0)), "a�b"));
    amdt_free(d);
}
static void malformed_utf8(void)
{
    const unsigned char bad[][4] = {
        {0x80,0,0,0}, {0xc0,0xaf,0,0}, {0xe0,0x80,0x80,0},
        {0xed,0xa0,0x80,0}, {0xf4,0x90,0x80,0x80}, {0xf0,0x9f,0,0}, {0xff,0,0,0}
    };
    const size_t len[] = {1,2,3,3,4,2,1};
    size_t i;
    for (i=0; i<sizeof(len)/sizeof(len[0]); i++) {
        amdt_document *d = (amdt_document *)1;
        CHECK(amdt_parse(bad[i], len[i], NULL, &d) == AMDT_INVALID_UTF8);
        CHECK(d == NULL);
    }
    amdt_free(parse("中文 Ελληνικά العربية é 😀", 0));
}
static void limits(void)
{
    amdt_document *d = NULL;
    amdt_options o;
    amdt_options_init(&o); o.max_source_bytes = 3;
    CHECK(amdt_parse("abcd", 4, &o, &d) == AMDT_LIMIT && !d);
    amdt_options_init(&o); o.max_nodes = 1;
    CHECK(amdt_parse("a", 1, &o, &d) == AMDT_LIMIT && !d);
    amdt_options_init(&o); o.max_depth = 1;
    CHECK(amdt_parse("a", 1, &o, &d) == AMDT_LIMIT && !d);
    amdt_options_init(&o); o.max_text_bytes = 1;
    CHECK(amdt_parse("&copy;", 6, &o, &d) == AMDT_LIMIT && !d);
    amdt_options_init(&o); o.max_text_bytes = 0;
    CHECK(amdt_parse(NULL, 0, &o, &d) == AMDT_OK && d);
    amdt_free(d);
    CHECK(amdt_parse(NULL, 1, NULL, &d) == AMDT_INVALID_ARGUMENT && !d);
}
/* Marks, notes and ways back: made of nodes that every page knows. */
static void footnotes(void)
{
    static const char md[] = "a[^b] c[^1][^b]\n\n|t[^1]|\n|-|\n\n[^1]: one\n[^no]: none\n[^b]:\n    q\n";
    amdt_document *d;
    amdt_options o;
    const amdt_node *list, *item;
    amdt_options_init(&o); o.gfm = 1; o.footnotes = 2;
    CHECK(amdt_parse(md, strlen(md), &o, &d) == AMDT_INVALID_ARGUMENT && !d);
    o.footnotes = 1;
    CHECK(amdt_parse(md, strlen(md), &o, &d) == AMDT_OK);
    invariants(d);
    CHECK(eq(child_text(d, need(d, AMDT_LINK, 0)), "[1]") && eq(child_text(d, need(d, AMDT_LINK, 1)), "[2]"));
    CHECK(eq(child_text(d, need(d, AMDT_LINK, 2)), "[1]") && eq(child_text(d, need(d, AMDT_LINK, 3)), "[2]"));
    CHECK(eq(amdt_string(d, need(d, AMDT_LINK, 0)->target), "[^b]"));
    list = need(d, AMDT_ORDERED_LIST, 0); need(d, AMDT_RULE, 0);
    CHECK(list->ordered_start == 1 && list->parent == 0 && list->next_sibling == AMDT_NONE);
    item = amdt_get_node(d, list->first_child);
    CHECK(need(d, AMDT_LINK, 0)->leads_to == list->first_child && need(d, AMDT_LINK, 2)->leads_to == list->first_child);
    CHECK(amdt_get_node(d, item->next_sibling)->next_sibling == AMDT_NONE);
    CHECK(need(d, AMDT_LINK, 1)->leads_to == item->next_sibling && need(d, AMDT_LINK, 3)->leads_to == item->next_sibling);
    CHECK(eq(child_text(d, need(d, AMDT_LINK, 4)), "^") && eq(child_text(d, need(d, AMDT_LINK, 5)), "^2"));
    CHECK(need(d, AMDT_LINK, 4)->leads_to == 1 && need(d, AMDT_LINK, 5)->leads_to == 1 && need(d, AMDT_LINK, 6)->leads_to == 1);
    CHECK(amdt_get_node(d, need(d, AMDT_LINK, 7)->leads_to)->kind == AMDT_TABLE_ROW && !nth(d, AMDT_LINK, 8));
    amdt_free(d);
    d = parse(md, 1); /* not asked for */
    CHECK(!nth(d, AMDT_RULE, 0) && !nth(d, AMDT_ORDERED_LIST, 0));
    amdt_free(d);
}
typedef struct { unsigned calls, stop; } cancellation;
static int cancel_after(void *context)
{
    cancellation *c = context;
    return ++c->calls >= c->stop;
}
static void cancellation_checks(void)
{
    amdt_options o;
    amdt_document *d = NULL;
    cancellation c = {0, 4};
    amdt_options_init(&o); o.cancel = cancel_after; o.cancel_context = &c;
    CHECK(amdt_parse("**abc**", 7, &o, &d) == AMDT_CANCELLED && !d);
    CHECK(c.calls == c.stop);
}
typedef struct { unsigned calls, fail_at, live; } allocator;
static void *test_alloc(void *ctx, size_t n)
{
    allocator *a = ctx;
    void *p;
    if (++a->calls == a->fail_at) return NULL;
    p = malloc(n);
    if (p) a->live++;
    return p;
}
static void *test_resize(void *ctx, void *p, size_t n)
{
    allocator *a = ctx;
    if (++a->calls == a->fail_at) return NULL;
    return realloc(p, n);
}
static void test_release(void *ctx, void *p)
{
    allocator *a = ctx;
    if (p) { CHECK(a->live); a->live--; free(p); }
}
static void allocation_failures(void)
{
    unsigned i;
    const char *input = "# Heading\n\n*abc* &copy; [link](url) ![img](url)\n\n"
                        "|x|y|\n|---|---|\n|z|w|\n\n"
                        "n[^1]\n\n[^1]: note\n\n"
                        "abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz";
    for (i = 1; i < 100; i++) {
        allocator a = {0, i, 0};
        amdt_options o;
        amdt_document *d = NULL;
        amdt_status s;
        amdt_options_init(&o);
        o.gfm = o.footnotes = 1;
        o.allocator.context = &a;
        o.allocator.allocate = test_alloc;
        o.allocator.resize = test_resize;
        o.allocator.release = test_release;
        s = amdt_parse(input, strlen(input), &o, &d);
        if (s == AMDT_OK) {
            CHECK(d && a.live && a.calls < i);
            invariants(d);
            amdt_free(d);
            CHECK(a.live == 0);
            break;
        }
        CHECK(s == AMDT_OUT_OF_MEMORY && d == NULL && a.live == 0);
    }
    CHECK(i > 5 && i < 100);
    printf("  model allocation failure points verified: %u\n", i-1);
}
static void separate_documents(void)
{
    amdt_document *d = parse("# one", 0), *e = parse("# two", 1);
    CHECK(eq(child_text(d, need(d, AMDT_HEADING, 0)), "one"));
    amdt_free(e);
    CHECK(eq(child_text(d, need(d, AMDT_HEADING, 0)), "one"));
    amdt_free(d);
}
static void fuzz_ascii(void)
{
    uint32_t seed = 1, i, j;
    const char alphabet[] = "abc\n>#*_-[]()!&;|~`0123\t ";
    for (i = 0; i < 500; i++) {
        char buf[256];
        amdt_document *d = NULL;
        amdt_options o;
        size_t n = i % sizeof(buf);
        for (j = 0; j < n; j++) {
            seed = seed * 1664525u + 1013904223u;
            buf[j] = alphabet[(seed >> 16) % (sizeof(alphabet)-1)];
        }
        amdt_options_init(&o); o.gfm = i & 1;
        CHECK(amdt_parse(buf, n, &o, &d) == AMDT_OK);
        invariants(d);
        amdt_free(d);
    }
}
int main(void)
{
    unsigned count = 0;
    RUN(empty); RUN(headings_emphasis); RUN(setext_and_nested_lists);
    RUN(tasks_and_bom); RUN(table_and_strike); RUN(table_code_pipe_escape); RUN(links_and_images);
    RUN(reference_link_and_extensions); RUN(entities); RUN(code_and_breaks); RUN(fenced_code_variants); RUN(fence_eof_indent_and_quotes);
    RUN(footnotes); RUN(html_inert); RUN(preserve_source); RUN(malformed_utf8); RUN(limits);
    RUN(cancellation_checks); RUN(allocation_failures); RUN(separate_documents);
    RUN(fuzz_ascii);
    printf("%u semantic/robustness test groups passed\n", count);
    return 0;
}
