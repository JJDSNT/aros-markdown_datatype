#include "amdt_textrows.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)

static uint16_t advance[256];
static int failed;
static int cancel_now(void *c) { (void)c; return 1; }

/* One line per row; x gaps become spaces, one per character width. */
static char *dump(const char *md, size_t length, uint32_t columns, int styles)
{
    amdt_document *doc;
    amdt_textrows rows;
    amdt_textrows_options o;
    static char buffer[65536];
    const uint32_t digit = 8;
    size_t n = 0;
    uint32_t i, at = 0, seen = 0;
    memset(&o, 0, sizeof(o));
    for (i = 0; i < 256; ++i) advance[i] = (uint16_t)digit;
    o.width = columns * digit; o.height = 8; o.baseline = 6; o.advance = advance;
    CHECK(amdt_text_parse(md, length, &doc) == AMDT_OK);
    CHECK(amdt_textrows_build(doc, &o, &rows) == AMDT_OK);
    amdt_free(doc); /* the rows must not refer to it */
    for (i = 0; i < rows.run_count; ++i) {
        const amdt_textrun *r = &rows.runs[i];
        CHECK(r->x + r->width <= AMDT_TEXTROWS_MAX_X && r->x + r->width <= rows.width);
        CHECK(r->width == r->length * digit && r->x >= at && r->text + r->length <= rows.text_length);
        for (; at < r->x; at += digit) buffer[n++] = ' ';
        if (styles && r->style) n += (size_t)sprintf(buffer + n, "{%u:", (unsigned)r->style);
        if (r->length) memcpy(buffer + n, rows.text + r->text, r->length);
        n += r->length; at = r->x + r->width;
        if (styles && r->style) buffer[n++] = '}';
        CHECK(n < sizeof(buffer) - 1024);
        if (r->last) { buffer[n++] = '\n'; at = 0; ++seen; }
    }
    CHECK(seen == rows.rows && (!rows.run_count || rows.runs[rows.run_count - 1].last));
    amdt_textrows_free(&rows);
    buffer[n] = 0;
    return buffer;
}

static void expect(const char *name, const char *md, uint32_t columns, int styles, const char *want)
{
    const char *got = dump(md, strlen(md), columns, styles);
    if (strcmp(got, want)) { fprintf(stderr, "FAIL %s\n--- got\n%s--- want\n%s", name, got, want); failed = 1; }
    else printf("PASS %s\n", name);
}

/* FILE WIDTH ADVANCES: print every run as row, x, width, style and text, with
 * the 256 advances of a guest's font, to compare with that guest. */
static int print_runs(const char *file, const char *width, const char *font)
{
    static char source[1u << 22];
    amdt_document *doc;
    amdt_textrows rows;
    amdt_textrows_options o;
    uint32_t i, row = 0;
    size_t n;
    FILE *f = fopen(font, "r");
    CHECK(f);
    for (i = 0; i < 256; ++i) { unsigned v; CHECK(fscanf(f, "%u", &v) == 1); advance[i] = (uint16_t)v; }
    fclose(f);
    CHECK((f = fopen(file, "rb")) != NULL);
    n = fread(source, 1, sizeof(source), f);
    fclose(f);
    memset(&o, 0, sizeof(o));
    o.width = (uint32_t)atoi(width); o.height = 8; o.baseline = 6; o.advance = advance;
    CHECK(amdt_text_parse(source, n, &doc) == AMDT_OK);
    CHECK(amdt_textrows_build(doc, &o, &rows) == AMDT_OK);
    for (i = 0; i < rows.run_count; ++i) {
        const amdt_textrun *r = &rows.runs[i];
        printf("%u\t%u\t%u\t%u\t", (unsigned)row, (unsigned)r->x, (unsigned)r->width, (unsigned)r->style);
        if (r->length) fwrite(rows.text + r->text, 1, r->length, stdout);
        putchar('\n');
        row += (uint32_t)(r->last != 0);
    }
    amdt_textrows_free(&rows);
    amdt_free(doc);
    return 0;
}

int main(int argc, char **argv)
{
    amdt_document *doc;
    if (argc == 4) return print_runs(argv[1], argv[2], argv[3]);
    expect("headings and styles", "# Um\n\n## Dois\n\na **b** *c* [d e](u) `f`\n", 40, 1,
           "{5:Um}\n\n{1:Dois}\n\na {1:b} {2:c} {12:d e} f\n");
    expect("wrap", "aaa bbb ccc ddd\n", 8, 0, "aaa bbb\nccc ddd\n");
    expect("tight and nested lists", "- a\n- b\n  1. c\n  2. d\n- [x] e\n- [ ] f\n\nend\n", 40, 0,
           "  - a\n  - b\n     1. c\n     2. d\n[x] e\n[ ] f\n\nend\n");
    expect("loose list", "3) a\n\n4) b\n", 40, 0, " 3) a\n\n 4) b\n");
    expect("quote", "> a\n> b\n>\n> - c\n", 8, 0, " |  a b\n\n |    - c\n");
    expect("list item starting with a quote", "- > a\n", 40, 0, "  -  |  a\n");
    expect("code keeps spaces and tabs", "```c\nif (x)\n\ty  = 1;\n```\n", 10, 0, "  if (x)\n      y  = 1;\n");
    expect("rule", "a\n\n---\n\nb\n", 10, 0, "a\n\n----------\n\nb\n");
    expect("table", "|A|Bb|\n|-|-:|\n|xyz|1|\n|u|22|\n", 40, 1,
           " {1:A}    {1:Bb}\n---------\n xyz   1\n u    22\n");
    expect("character equivalents",
           "\xc3\xa9 \xe2\x80\x94 \xe2\x80\x9cq\xe2\x80\x9d \xe2\x80\xa6 \xe2\x82\xac \xf0\x9f\x8e\x89 \xe6\x97\xa5 e\xcc\x81\n", 60, 0,
           "\xe9 - \"q\" ... EUR ? ? e\n");
    expect("byte order mark", "\xef\xbb\xbf# T\n", 40, 1, "{5:T}\n");
    expect("ISO-8859-1 source", "# Avalia\xe7\xe3o\n", 40, 0, "Avalia\xe7\xe3o\n");
    expect("empty", "", 40, 0, "");
    dump("> - > - > - deep\n", 17, 1, 0); /* clamped indents */

    CHECK(amdt_text_parse("# a\0b\n", 6, &doc) == AMDT_INVALID_UTF8 && !doc);
    CHECK(amdt_text_parse("\x89PNG\r\n\x1a\n\xff\xfe", 10, &doc) == AMDT_INVALID_UTF8 && !doc);
    puts("PASS binary data rejected");
    {
        amdt_textrows rows;
        amdt_textrows_options o;
        size_t n = 20000;
        char *line = malloc(n);
        CHECK(line);
        memset(line, 'x', n); memcpy(line, "    ", 4);
        memset(&o, 0, sizeof(o));
        o.width = 320; o.height = 8; o.baseline = 6; o.advance = advance;
        CHECK(amdt_text_parse(line, n, &doc) == AMDT_OK);
        CHECK(amdt_textrows_build(doc, &o, &rows) == AMDT_OK);
        CHECK(rows.width <= AMDT_TEXTROWS_MAX_X && rows.width > 60000 && rows.rows == 1);
        amdt_textrows_free(&rows);
        o.cancel = cancel_now;
        CHECK(amdt_textrows_build(doc, &o, &rows) == AMDT_CANCELLED && !rows.runs && !rows.text);
        o.cancel = NULL; o.baseline = 8;
        CHECK(amdt_textrows_build(doc, &o, &rows) == AMDT_INVALID_ARGUMENT);
        amdt_free(doc); free(line);
        puts("PASS width limit, cancellation and arguments");
    }
    {
        static const char in[] = "a\tb\nção “x” … \xe2\x84\xa2\xe2\x84\xa2 e\xcc\x81";
        char out[2 * sizeof(in)];
        size_t n = amdt_text_latin1(in, sizeof(in) - 1, out);
        CHECK(n == 26 && !memcmp(out, "a\tb\n\xe7\xe3o \"x\" ... (TM)(TM) e", n));
        puts("PASS plain text in ISO-8859-1");
    }
    {
        /* Every range of the rows: what is found must give, in ISO-8859-1,
         * the bytes of that range without marks, rules and row ends. */
        static const char md[] = "# T\xc3\xadtulo \xce\xb1\n\n- um\tdois **tr\xc3\xaas** \xe2\x80\xa6 fim\n- [x] e\xcc\x81\n\n> cita\n\n---\n\n"
                                 "```\na:\n\tcc -o x\n```\n\n| A | Bb |\n|---|---:|\n| \xe6\xbc\xa2 | 1 |\n";
        amdt_textrows rows; amdt_textrows_options o; amdt_selection s; uint32_t i, from, to, found = 0;
        memset(&o, 0, sizeof(o)); o.width = 96; o.height = 8; o.baseline = 6; o.advance = advance;
        CHECK(amdt_text_parse(md, sizeof(md) - 1, &doc) == AMDT_OK && amdt_textrows_build(doc, &o, &rows) == AMDT_OK);
        for (from = 0; from < rows.run_count; ++from) for (to = from; to < rows.run_count; ++to) {
            uint32_t p, q;
            for (p = 0; p <= rows.runs[from].length; ++p) for (q = from == to ? p : 0; q <= rows.runs[to].length; ++q) {
                CHECK(amdt_textrows_locate(doc, &o, &rows, from, p, to, q, &s) == AMDT_OK);
                if (s.document) { ++found; CHECK(amdt_selection_valid(doc, &s)); }
            }
        }
        CHECK(found);
        for (i = 0; i < rows.run_count; ++i) {
            const amdt_textrun *r = &rows.runs[i]; char utf8[256], latin[512]; size_t n, k, j = 0;
            CHECK(amdt_textrows_locate(doc, &o, &rows, i, 0, i, r->length, &s) == AMDT_OK);
            if (!s.document) continue; /* a mark or a rule */
            CHECK(amdt_selection_copy(doc, &s, utf8, sizeof(utf8), &n) == AMDT_OK);
            n = amdt_text_latin1(utf8, n, latin);
            /* the run may begin with a mark and has spaces for a tab */
            for (k = 0; k < n; ++k) {
                if (latin[k] == '\t' || latin[k] == '\n' || latin[k] == ' ') continue;
                while (j < r->length && rows.text[r->text + j] != latin[k]) ++j;
                if (j == r->length) { fprintf(stderr, "run %u [%.*s] copy [%.*s]\n", (unsigned)i, (int)r->length, rows.text + r->text, (int)n, latin); CHECK(0); }
                ++j;
            }
        }
        i = rows.run_count - 1;
        CHECK(amdt_textrows_locate(doc, &o, &rows, 0, 0, i, rows.runs[i].length, &s) == AMDT_OK);
        { char utf8[512]; size_t n;
          CHECK(amdt_selection_copy(doc, &s, utf8, sizeof(utf8) - 1, &n) == AMDT_OK); utf8[n] = 0;
          CHECK(strstr(utf8, "T\xc3\xadtulo \xce\xb1") && strstr(utf8, "a:\n\tcc -o x") && strstr(utf8, "\xe6\xbc\xa2\t1")); }
        CHECK(amdt_textrows_locate(doc, &o, &rows, 0, 0, i + 1, 0, &s) == AMDT_INVALID_ARGUMENT);
        o.width = 40;
        CHECK(amdt_textrows_locate(doc, &o, &rows, 0, 0, i, 0, &s) == AMDT_INVALID_ARGUMENT && !s.document);
        amdt_textrows_free(&rows); amdt_free(doc);
        {
            /* a recipe: tabs belong to the rows they indent */
            static const struct { uint32_t from, at, to, end; const char *want; } cut[] = {
                {0, 0, 0, 4, "all:"}, {0, 0, 1, 0, "all:\n\t"}, {0, 0, 1, 2, "all:\n\tcc"}, {1, 0, 1, 2, "cc"},
                {1, 0, 3, 2, "\tcc\n\n\t\trm"}, {1, 1, 3, 2, "c\n\n\t\trm"}, {0, 4, 1, 0, "" /* no character: the caller has its rows */}, {1, 0, 2, 0, "\tcc"},
            };
            static const char make[] = "```\nall:\n\tcc\n\n\t\trm\n```\n";
            CHECK(amdt_text_parse(make, sizeof(make) - 1, &doc) == AMDT_OK && amdt_textrows_build(doc, &o, &rows) == AMDT_OK && rows.run_count == 4);
            for (i = 0; i < sizeof(cut) / sizeof(cut[0]); ++i) {
                char got[64] = ""; size_t n = 0;
                CHECK(amdt_textrows_locate(doc, &o, &rows, cut[i].from, cut[i].at, cut[i].to, cut[i].end, &s) == AMDT_OK);
                if (s.document) CHECK(amdt_selection_copy(doc, &s, got, sizeof(got) - 1, &n) == AMDT_OK);
                got[n] = 0;
                if (strcmp(got, cut[i].want)) { fprintf(stderr, "cut %u: got [%s] want [%s]\n", (unsigned)i, got, cut[i].want); failed = 1; }
            }
            amdt_textrows_free(&rows); amdt_free(doc);
        }
        puts("PASS document text behind the rows");
    }
    if (failed) return 1;
    puts("17 text row groups passed");
    return 0;
}
