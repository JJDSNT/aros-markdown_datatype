/* The page of the native renderer with fonts of known widths, drawn into an
 * array of bytes: one for each pixel. */
#include "amdt_controller.h"
#include "amdt_plain.h"
#include "amdt_textrows.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)

static amdt_plain_face faces[AMDT_FACES];
static amdt_plain_options options;
static int stop_now(void *c) { (void)c; return 1; }

static void fonts(int proportional)
{
    static const uint16_t ascent[AMDT_FACES] = { 9, 9, 9, 9, 8, 8, 18, 14, 11 };
    unsigned i, c;
    memset(&options, 0, sizeof(options));
    for (i = 0; i < AMDT_FACES; ++i) {
        for (c = 0; c < 256; ++c)
            faces[i].advance[c] = (uint16_t)(!proportional || i == AMDT_FACE_MONO || i == AMDT_FACE_MONO_BOLD ? ascent[i] * 7 / 8 :
                                             3 + c * 7 % ascent[i]);
        faces[i].ascent = ascent[i]; faces[i].descent = 3;
        options.face[i] = &faces[i];
    }
}

typedef struct {
    unsigned char *pixels;
    uint32_t width, height; /* of the array */
    amdt_page_rect clip;
    char text[65536];
    size_t length;
    unsigned calls;
} canvas;

static void dot(canvas *c, int64_t x, int64_t y, unsigned char value)
{
    if (x >= c->clip.x && x < (int64_t)c->clip.x + c->clip.width && y >= c->clip.y && y < (int64_t)c->clip.y + c->clip.height)
        c->pixels[(size_t)y * c->width + (size_t)x] = value;
}

static void fill(void *context, int32_t x, int32_t y, uint32_t w, uint32_t h, unsigned colour)
{
    int64_t i, k;
    CHECK(w && h && colour < AMDT_COLOURS);
    for (k = y; k < (int64_t)y + h; ++k) for (i = x; i < (int64_t)x + w; ++i) dot(context, i, k, (unsigned char)colour);
}

static void text(void *context, int32_t x, int32_t baseline, const char *bytes, uint32_t count, unsigned face, unsigned colour)
{
    canvas *c = context;
    uint32_t i, k, j;
    CHECK(count && face < AMDT_FACES && colour < AMDT_COLOURS);
    ++c->calls;
    CHECK(c->length + count + 32 < sizeof(c->text));
    c->length += (size_t)sprintf(c->text + c->length, "%u.%u:%.*s\n", face, colour, (int)count, bytes);
    for (i = 0; i < count; ++i) {
        unsigned char b = (unsigned char)bytes[i];
        for (k = 1; k + 1 < faces[face].advance[b]; ++k)
            for (j = 1; j <= faces[face].ascent; ++j)
                if ((b * 31u + k * 7u + j * 3u) % 3u == 0) dot(c, (int64_t)x + k, (int64_t)baseline - j, (unsigned char)(16 + face * 16 + colour));
        x += faces[face].advance[b];
    }
}

static void canvas_new(canvas *c, uint32_t width, uint32_t height)
{
    memset(c, 0, sizeof(*c));
    c->width = width; c->height = height; c->clip = (amdt_page_rect){ 0, 0, width, height };
    CHECK((c->pixels = malloc((size_t)width * height)) != NULL);
    memset(c->pixels, 255, (size_t)width * height);
}

static void draw(canvas *c, const void *page, const amdt_page_rect *part, const amdt_selection *s, uint32_t focus)
{
    amdt_plain_painter to = { c, fill, text };
    c->clip = *part;
    CHECK(amdt_plain_paint(page, &to, part, 0, 0, s, focus) == AMDT_OK);
}

static amdt_document *parse(const char *md, size_t n)
{
    amdt_document *doc;
    CHECK(amdt_text_parse(md, n, &doc) == AMDT_OK);
    return doc;
}

static const void *open_page(const char *md, uint32_t width, amdt_document **doc, amdt_viewer **v)
{
    *doc = parse(md, strlen(md));
    CHECK(amdt_viewer_create_page(*doc, &amdt_plain_ops, &options, width, 200, v) == AMDT_OK);
    return amdt_viewer_page_of(*v, &amdt_plain_ops);
}

static void expect(const char *name, const char *md, uint32_t width, const char *want)
{
    static canvas c;
    amdt_document *doc;
    amdt_viewer *v;
    const void *page = open_page(md, width, &doc, &v);
    amdt_page_rect all = { 0, 0, width, amdt_plain_ops.height(page) };
    canvas_new(&c, width, all.height);
    draw(&c, page, &all, NULL, 0);
    if (strcmp(c.text, want)) { fprintf(stderr, "FAIL %s\n--- got\n%s--- want\n%s", name, c.text, want); exit(1); }
    free(c.pixels); amdt_viewer_free(v); amdt_free(doc);
    printf("PASS %s\n", name);
}

/* Whatever part is drawn, it is what the whole shows there; and a selection
 * changes only the rows it is said to change. */
static void parts(const char *name, const char *md, size_t n)
{
    static const uint32_t widths[] = { 90, 211, 560 };
    unsigned w, i;
    for (w = 0; w < 3; ++w) {
        static canvas whole, piece, marked;
        amdt_document *doc = parse(md, n);
        amdt_viewer *v;
        const void *page;
        uint32_t y, height, step, width, top, bottom, t2, b2;
        amdt_page_rect all;
        amdt_page_position at, end;
        amdt_selection s;
        CHECK(amdt_viewer_create_page(doc, &amdt_plain_ops, &options, widths[w], 200, &v) == AMDT_OK);
        page = amdt_viewer_page_of(v, &amdt_plain_ops);
        height = amdt_plain_ops.height(page); width = amdt_plain_ops.width(page);
        { /* a page that went through other widths is the same */
            static const uint32_t way[] = { 40, 1500, 300, 301, 97, 640 };
            static canvas fresh, used;
            amdt_viewer *u;
            const void *other;
            CHECK(amdt_viewer_create_page(doc, &amdt_plain_ops, &options, 220, 200, &u) == AMDT_OK);
            for (i = 0; i < 6; ++i) CHECK(amdt_viewer_resize(u, way[i], 200) == AMDT_OK && amdt_viewer_resize(u, widths[(w + i) % 3], 200) == AMDT_OK);
            CHECK(amdt_viewer_resize(u, widths[w], 200) == AMDT_OK);
            other = amdt_viewer_page_of(u, &amdt_plain_ops);
            CHECK(amdt_plain_ops.height(other) == height && amdt_plain_ops.width(other) == width);
            all = (amdt_page_rect){ 0, 0, width, height };
            canvas_new(&fresh, width, height); canvas_new(&used, width, height);
            draw(&fresh, page, &all, NULL, 0); draw(&used, other, &all, NULL, 0);
            CHECK(!memcmp(fresh.pixels, used.pixels, (size_t)width * height) && !strcmp(fresh.text, used.text));
            free(fresh.pixels); free(used.pixels); amdt_viewer_free(u);
        }
        if (width < widths[w]) width = widths[w];
        all = (amdt_page_rect){ 0, 0, width, height };
        canvas_new(&whole, width, height); canvas_new(&piece, width, height); canvas_new(&marked, width, height);
        draw(&whole, page, &all, NULL, 0);
        for (y = 0, step = 1; y < height; y += step, step = step * 5 % 37 + 1) {
            amdt_page_rect part = { 0, y, width, step < height - y ? step : height - y };
            piece.length = 0; draw(&piece, page, &part, NULL, 0);
        }
        CHECK(!memcmp(whole.pixels, piece.pixels, (size_t)width * height));
        for (y = 0; y < width; y += 61) {
            amdt_page_rect part = { y, 0, 61 < width - y ? 61 : width - y, height };
            piece.length = 0; draw(&piece, page, &part, NULL, 0);
        }
        CHECK(!memcmp(whole.pixels, piece.pixels, (size_t)width * height));
        for (i = 0; i < 12; ++i) {
            if (amdt_plain_ops.caret_at(page, (int32_t)(i * 97 % width), (int32_t)(i * 131 % height), 0, 0, &at) != AMDT_OK) break;
            CHECK(amdt_plain_ops.caret_at(page, (int32_t)(i * 57 % width), (int32_t)(i * 211 % height), 0, 0, &end) == AMDT_OK);
            CHECK(amdt_plain_ops.selection(page, at, end, &s) == AMDT_OK);
            marked.length = 0; draw(&marked, page, &all, &s, 0);
            CHECK(amdt_plain_rows(page, s.start, &top, &bottom) == AMDT_OK && amdt_plain_rows(page, s.end, &t2, &b2) == AMDT_OK);
            if (t2 < top) top = t2;
            if (b2 > bottom) bottom = b2;
            CHECK(!memcmp(whole.pixels, marked.pixels, (size_t)width * top));
            CHECK(!memcmp(whole.pixels + (size_t)width * bottom, marked.pixels + (size_t)width * bottom, (size_t)width * (height - bottom)));
        }
        free(whole.pixels); free(piece.pixels); free(marked.pixels);
        amdt_viewer_free(v); amdt_free(doc);
    }
    printf("PASS parts of %s\n", name);
}

/* From one end to the other with the keys, and back over the same places. */
static void keys(const char *name, const char *md, size_t n, uint32_t width)
{
    amdt_document *doc = parse(md, n);
    amdt_viewer *v;
    const void *page;
    amdt_page_position at, next, last, *path;
    amdt_page_rect r, q;
    size_t count = 0, cap = n * 2 + 16, i;
    CHECK(amdt_viewer_create_page(doc, &amdt_plain_ops, &options, width, 200, &v) == AMDT_OK);
    page = amdt_viewer_page_of(v, &amdt_plain_ops);
    CHECK((path = malloc(cap * sizeof(*path))) != NULL);
    CHECK(amdt_plain_ops.edge(page, 0, &at) == AMDT_OK && amdt_plain_ops.edge(page, 1, &last) == AMDT_OK);
    for (;;) {
        amdt_page_position again;
        CHECK(count < cap); path[count++] = at;
        CHECK(amdt_plain_ops.caret_rect(page, at, &r) == AMDT_OK);
        /* A click on the caret puts it there again, or at its other side. */
        CHECK(amdt_plain_ops.caret_at(page, (int32_t)r.x, (int32_t)r.y, 0, 0, &again) == AMDT_OK);
        CHECK(amdt_plain_ops.caret_rect(page, again, &q) == AMDT_OK && q.x == r.x && q.y == r.y);
        if (amdt_plain_ops.step(page, at, 1, &next) != AMDT_OK) break;
        CHECK(next.scope > at.scope || (next.scope == at.scope && next.position.stop > at.position.stop));
        at = next;
    }
    CHECK(at.scope == last.scope && at.position.stop == last.position.stop);
    for (i = count - 1; i-- > 0;) {
        CHECK(amdt_plain_ops.step(page, at, -1, &next) == AMDT_OK);
        CHECK(next.scope < at.scope || (next.scope == at.scope && next.position.stop < at.position.stop));
        at = next;
        /* Between two styles both sides are one place, so places are compared. */
        CHECK(amdt_plain_ops.caret_rect(page, at, &r) == AMDT_OK);
        CHECK(amdt_plain_ops.caret_rect(page, path[i], &q) == AMDT_OK);
        if (at.scope == path[i].scope) CHECK(at.position.stop == path[i].position.stop);
        else CHECK(q.x == r.x && q.y == r.y);
    }
    CHECK(amdt_plain_ops.step(page, at, -1, &next) == AMDT_INVALID_ARGUMENT);
    { /* down and up again */
        uint32_t x, y, from, lines = 0, up = 0;
        CHECK(amdt_plain_ops.edge(page, 0, &at) == AMDT_OK);
        CHECK(amdt_plain_ops.caret_point(page, at, &x, &from) == AMDT_OK);
        while (amdt_plain_ops.vertical(page, at, 1, x, &next) == AMDT_OK) {
            uint32_t ignored;
            CHECK(amdt_plain_ops.caret_point(page, next, &ignored, &y) == AMDT_OK && y > from);
            at = next; from = y; ++lines;
        }
        while (amdt_plain_ops.vertical(page, at, -1, x, &next) == AMDT_OK) { at = next; ++up; }
        CHECK(lines == up);
    }
    free(path); amdt_viewer_free(v); amdt_free(doc);
    printf("PASS keys in %s, %lu places\n", name, (unsigned long)count);
}

static void targets(void)
{
    static const char md[] = "# One\n\n[a](#two) and [b *c*](http://x) end\n\n- item [d](#deep)\n\n```\ncode\n```\n\n## Two\n\n> ### Deep\n>\n> text\n";
    amdt_document *doc;
    amdt_viewer *v;
    const void *page = open_page(md, 300, &doc, &v);
    amdt_viewer_event event;
    amdt_viewer_state state;
    amdt_page_rect r[4];
    uint32_t seen[4], n, i;
    amdt_action a;
    for (i = 0; i < 4; ++i) {
        CHECK(amdt_viewer_focus_step(v, 1) == AMDT_OK);
        seen[i] = amdt_viewer_focus(v);
        CHECK(seen[i] && (!i || seen[i] > seen[i - 1]));
        CHECK(amdt_plain_ops.target(page, seen[i], r, 4, &n) == AMDT_OK && n == 1);
        if (i < 3) {
            CHECK(amdt_plain_ops.action_at(page, 300, 2000, (int32_t)(r[0].x + r[0].width - 1), (int32_t)r[0].y, 0, 0, &a) == AMDT_OK && a.node == seen[i]);
            CHECK(amdt_plain_ops.action_at(page, 300, 2000, (int32_t)(r[0].x + r[0].width), (int32_t)r[0].y, 0, 0, &a) == AMDT_OK && a.node != seen[i]);
        }
    }
    /* the sign in the corner of the code: a click gives the code to copy */
    CHECK(amdt_viewer_scroll(v, 0, 0) == AMDT_OK && amdt_viewer_state_get(v, &state) == AMDT_OK);
    CHECK(amdt_plain_ops.action_at(page, 300, 2000, (int32_t)(r[0].x + r[0].width - 8), (int32_t)(r[0].y + r[0].height / 2), 0, 0, &a) == AMDT_OK);
    CHECK(a.kind == AMDT_ACTION_COPY_CODE && a.node == seen[3]);
    CHECK(amdt_plain_ops.action_at(page, 300, 2000, (int32_t)(r[0].x + 20), (int32_t)(r[0].y + r[0].height / 2), 0, 0, &a) == AMDT_OK);
    CHECK(a.kind == AMDT_ACTION_NONE);
    CHECK(amdt_viewer_focus_step(v, 1) == AMDT_OK && amdt_viewer_focus(v) == seen[0]);
    CHECK(amdt_viewer_focus_step(v, -1) == AMDT_OK && amdt_viewer_focus(v) == seen[3]);
    CHECK(amdt_viewer_resize(v, 300, 40) == AMDT_OK && amdt_viewer_scroll(v, 0, 0) == AMDT_OK);
    CHECK(amdt_viewer_activate(v, seen[2], &event) == AMDT_OK && event.navigation.kind == AMDT_NAV_ANCHOR);
    CHECK(amdt_viewer_state_get(v, &state) == AMDT_OK && state.scroll_y > 0 && state.can_back);
    CHECK(amdt_viewer_back(v) && amdt_viewer_state_get(v, &state) == AMDT_OK && !state.scroll_y);
    amdt_viewer_free(v); amdt_free(doc);
    puts("PASS links, code, anchors and going back");
}

/* The pointer over a target, and a press on it. */
static void pointer(void)
{
    amdt_document *doc;
    amdt_viewer *v;
    amdt_page_rect box[4];
    uint32_t link, code, n;
    int32_t x, y;
    const void *page = open_page("[link](#x)\n\n```\ncode\n```\n", 300, &doc, &v);
    CHECK(amdt_viewer_focus_step(v, 1) == AMDT_OK && (link = amdt_viewer_focus(v)));
    CHECK(amdt_viewer_focus_step(v, 1) == AMDT_OK && (code = amdt_viewer_focus(v)) != link);
    CHECK(amdt_plain_ops.target(page, link, box, 4, &n) == AMDT_OK && n == 1);
    CHECK(amdt_viewer_scroll(v, 0, 0) == AMDT_OK);
    x = (int32_t)box[0].x + 2; y = (int32_t)box[0].y + 2;
    CHECK(amdt_viewer_outlined(v) == code);
    CHECK(amdt_viewer_hover(v, x, y) == AMDT_OK && amdt_viewer_outlined(v) == link && amdt_viewer_focus(v) == code);
    CHECK(amdt_viewer_hover(v, -1, -1) == AMDT_OK && amdt_viewer_outlined(v) == code && !amdt_viewer_pressed(v));
    CHECK(amdt_viewer_down(v, x, y) == AMDT_OK && amdt_viewer_pressed(v) == link && amdt_viewer_outlined(v) == link);
    CHECK(amdt_viewer_pressed_boxes(v, box, 4, &n) == AMDT_OK && n == 1 && box[0].x + 2 == (uint32_t)x);
    CHECK(amdt_viewer_move(v, x + 9, y) == AMDT_OK && !amdt_viewer_pressed(v) && !amdt_viewer_outlined(v));
    amdt_viewer_cancel(v);
    CHECK(amdt_plain_ops.button(page, code, box, &n) == AMDT_OK && n == 1);
    x = (int32_t)(box[0].x + box[0].width / 2); y = (int32_t)(box[0].y + box[0].height / 2);
    CHECK(amdt_viewer_down(v, x, y) == AMDT_OK && amdt_viewer_pressed(v) == code);
    CHECK(amdt_viewer_pressed_boxes(v, box, 4, &n) == AMDT_OK && n == 1 && box[0].width < 40);
    amdt_viewer_cancel(v); CHECK(!amdt_viewer_pressed(v) && amdt_viewer_outlined(v) == code);
    amdt_viewer_free(v); amdt_free(doc);
    puts("PASS the target under the pointer and held down");
}

static void limits(void)
{
    static const char *const odd[] = { "", "---\n", "\n\n", "```\n```\n", "|a|\n|-|\n", "- \n- \n", "![](x)\n", "a\\\nb\n" };
    amdt_document *doc;
    amdt_viewer *v;
    unsigned i;
    for (i = 0; i < sizeof(odd) / sizeof(*odd); ++i) {
        static canvas c;
        amdt_page_position at, to;
        const void *page = open_page(odd[i], 1, &doc, &v);
        amdt_page_rect all = { 0, 0, 200, amdt_plain_ops.height(page) + 5 };
        canvas_new(&c, 200, all.height); draw(&c, page, &all, NULL, 0); free(c.pixels);
        if (amdt_plain_ops.edge(page, 0, &at) == AMDT_OK) {
            CHECK(amdt_plain_ops.caret_at(page, -9, -9, 0, 0, &to) == AMDT_OK);
            CHECK(amdt_plain_ops.caret_at(page, 9999, 9999, 0, 0, &to) == AMDT_OK);
        } else CHECK(amdt_plain_ops.caret_at(page, 0, 0, 0, 0, &to) == AMDT_INVALID_ARGUMENT);
        CHECK(amdt_viewer_focus_step(v, 1) == AMDT_OK);
        amdt_viewer_free(v); amdt_free(doc);
    }
    doc = parse("text", 4);
    options.cancel = stop_now;
    CHECK(amdt_viewer_create_page(doc, &amdt_plain_ops, &options, 100, 100, &v) == AMDT_CANCELLED);
    options.cancel = NULL; options.face[AMDT_FACE_MONO] = NULL;
    CHECK(amdt_viewer_create_page(doc, &amdt_plain_ops, &options, 100, 100, &v) == AMDT_INVALID_ARGUMENT);
    amdt_free(doc); fonts(0);
    puts("PASS empty and odd documents, cancelling, a missing font");
}

int main(int argc, char **argv)
{
    static char source[1u << 20];
    static const char sample[] =
        "# T\xc3\xadtulo\n\nab **cd**ef `x y` *i* ~~s~~ [link **b**](u)\nsoft\n\n> q1\n>\n> - n1\n>   1. n2\n>\n> q2\n\n"
        "7. seven\n\n   more\n8. eight\n\n- [ ] t\n- [x] u\n\n|a|bb|c|\n|-|:-:|-:|\n|one two three four five six|2||\n|x|a `b` c d e f g h|z|\n\n"
        "```\nint\tx;\n\n  y\n```\n\n<b>html</b>\n\n---\n\nAveryveryverylongwordthatdoesnotfitanywhereatallinthisnarrowcolumn e\xcc\x81nd\n";
    int i;
    fonts(0);
    expect("faces, colours and one call for one look", "# H\n\nab cd **ef** g [l m](u) `c d`\n", 560,
           "6.2:H\n0.1:ab cd \n1.1:ef\n0.1: g \n0.3:l m\n0.1: \n4.1:c d\n");
    expect("lists, numbers and tasks", "- a\n- b\n\n3) c\n4) d\n\n- [x] e\n", 560,
           "0.1:a\n0.1:b\n0.1:3)\n0.1:c\n0.1:4)\n0.1:d\n0.1:e\n");
    expect("columns keep their words", "|Alignment|text|\n|-|-|\n|Alignment|one two three four five|\n", 180,
           "1.1:Alignment\n1.1:text\n0.1:Alignment\n0.1:one two\n0.1:three four\n0.1:five\n");
    expect("characters of other sets", "a\xe2\x80\x94" "b \xc3\xa9 \xe2\x82\xac \xe6\xbc\xa2\n", 560, "0.1:a-b \xe9 EUR ?\n");
    targets(); pointer(); limits();
    for (i = 0; i < 2; ++i) {
        fonts(i);
        parts("the sample", sample, strlen(sample));
        keys("the sample", sample, strlen(sample), 560);
        keys("the narrow sample", sample, strlen(sample), 120);
    }
    for (i = 1; i < argc; ++i) {
        FILE *f = fopen(argv[i], "rb");
        size_t n;
        CHECK(f); n = fread(source, 1, sizeof(source), f); fclose(f);
        parts(argv[i], source, n); keys(argv[i], source, n, 400);
    }
    puts("plain page groups passed");
    return 0;
}
