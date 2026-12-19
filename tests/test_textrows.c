#include "amdt_textrows.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)

static uint16_t advance[256];
static int failed;
static int cancel_now(void *c) { (void)c; return 1; }

/* One line per row; x gaps become spaces, one per character width. */
static char *dump_at(const char *md, size_t length, uint32_t width, uint32_t digit, int styles)
{
    amdt_document *doc;
    amdt_textrows rows;
    amdt_textrows_options o;
    static char buffer[1u << 24];
    size_t n = 0;
    uint32_t i, at = 0, seen = 0;
    memset(&o, 0, sizeof(o));
    for (i = 0; i < 256; ++i) advance[i] = (uint16_t)digit;
    o.width = width; o.height = 8; o.baseline = 6; o.advance = advance;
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

static char *dump(const char *md, size_t length, uint32_t columns, int styles)
{ return dump_at(md, length, columns * 8, 8, styles); }

static void expect(const char *name, const char *md, uint32_t columns, int styles, const char *want)
{
    const char *got = dump(md, strlen(md), columns, styles);
    if (strcmp(got, want)) { fprintf(stderr, "FAIL %s\n--- got\n%s--- want\n%s", name, got, want); failed = 1; }
    else printf("PASS %s\n", name);
}

/* test-textrows FILE WIDTH DIGIT: print the rows, to compare with a guest. */
int main(int argc, char **argv)
{
    amdt_document *doc;
    if (argc == 4) {
        static char source[1u << 22];
        FILE *f = fopen(argv[1], "rb");
        size_t n;
        CHECK(f);
        n = fread(source, 1, sizeof(source), f);
        fclose(f);
        fputs(dump_at(source, n, (uint32_t)atoi(argv[2]), (uint32_t)atoi(argv[3]), 1), stdout);
        return 0;
    }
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
    if (failed) return 1;
    puts("15 text row groups passed");
    return 0;
}
