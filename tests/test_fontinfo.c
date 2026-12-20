/* The font catalogue: tables read from made-up files, and from real font
 * directories when given:  test-fontinfo [DIR...] */
#include "amdt_fontinfo.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)

typedef struct { const unsigned char *p; uint32_t n; } memory;

static int from_memory(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    const memory *m = context;
    if (offset > m->n || length > m->n - offset) return 0;
    memcpy(buffer, m->p + offset, length);
    return 1;
}

static void put16(unsigned char *p, uint32_t v) { p[0] = (unsigned char)(v >> 8); p[1] = (unsigned char)v; }
static void put32(unsigned char *p, uint32_t v) { put16(p, v >> 16); put16(p + 2, v); }

/* A file with cmap (format 4 and, if wide, 12), OS/2, post and name. */
static uint32_t make(unsigned char *f, const char *family, uint32_t weight, int italic, int fixed, int wide, int layout)
{
    unsigned char *t;
    uint32_t tables = 4 + (layout != 0), at = 12 + 16 * tables, i, len;
    const char *tags[] = {"OS/2", "cmap", "name", "post", "GSUB"};
    memset(f, 0, 4096);
    put32(f, 0x00010000u); put16(f + 4, tables);
    for (i = 0; i < tables; i++) {
        t = f + at;
        switch (i) {
        case 0: len = 96; put16(t + 4, weight); put16(t + 62, italic ? 1 : 0x40); break;
        case 1: { /* format 4: A..Z by delta; U+03A1..03A3 through the array, U+03A2 without a glyph.
                     * Format 12 when wide: the same and U+1F600..1F64F. */
            uint32_t records = wide ? 2 : 1, s4 = 4 + 8 * records, s12 = s4 + 46;
            unsigned char *s = t + s4;
            put16(t + 2, records);
            put16(t + 4, 3); put16(t + 6, 1); put32(t + 8, s4);
            if (wide) { put16(t + 12, 3); put16(t + 14, 10); put32(t + 16, s12); }
            put16(s, 4); put16(s + 2, 46); put16(s + 6, 6);
            put16(s + 14, 0x5a); put16(s + 16, 0x3a3); put16(s + 18, 0xffff);
            put16(s + 22, 0x41); put16(s + 24, 0x3a1); put16(s + 26, 0xffff);
            put16(s + 28, 0x10000u - 0x40); put16(s + 30, 0); put16(s + 32, 1);
            put16(s + 34, 0); put16(s + 36, 4); put16(s + 38, 0);
            put16(s + 40, 30); put16(s + 42, 0); put16(s + 44, 31);
            len = s12;
            if (wide) {
                unsigned char *w = t + s12;
                static const uint32_t groups[][3] = { {0x41, 0x5a, 1}, {0x3a1, 0x3a1, 30}, {0x3a3, 0x3a3, 31},
                                                      {0x1f600, 0x1f64f, 40} };
                uint32_t g;
                put16(w, 12); put32(w + 4, 16 + 12 * 4); put32(w + 12, 4);
                for (g = 0; g < 4; g++) { put32(w + 16 + 12 * g, groups[g][0]); put32(w + 20 + 12 * g, groups[g][1]); put32(w + 24 + 12 * g, groups[g][2]); }
                len += 16 + 12 * 4;
            }
            break;
        }
        case 2: {
            uint32_t n = (uint32_t)strlen(family), k;
            put16(t + 2, 1); put16(t + 4, 6 + 12);
            put16(t + 6, 3); put16(t + 8, 1); put16(t + 10, 0x409); put16(t + 12, 1); put16(t + 14, 2 * n);
            for (k = 0; k < n; k++) put16(t + 18 + 2 * k, (unsigned char)family[k]);
            len = 18 + 2 * n;
            break;
        }
        case 3: len = 32; put32(t + 12, fixed != 0); break;
        default: len = 10; break;
        }
        memcpy(f + 12 + 16 * i, tags[i], 4); put32(f + 20 + 16 * i, at); put32(f + 24 + 16 * i, len);
        at += (len + 3) & ~3u;
    }
    return at;
}

static amdt_font_info info_of(unsigned char *f, uint32_t n)
{
    memory m = {f, n};
    amdt_font_info i;
    CHECK(amdt_font_info_read(from_memory, &m, n, &i) == AMDT_OK);
    return i;
}

static void made_up(void)
{
    static unsigned char f[6][4096];
    amdt_font_info in[6];
    amdt_font_family *fam;
    uint32_t n, k, chosen[4], *need, count;
    static const char text[] = "A\xce\xa1\xce\xa2\xce\xa3 \xf0\x9f\x98\x80 \xe2\x80\x8d\xef\xb8\x8f\xc3\xa9";
    in[0] = info_of(f[0], make(f[0], "Sample Sans", 400, 0, 0, 0, 0));
    in[1] = info_of(f[1], make(f[1], "sample sans", 700, 0, 0, 0, 0));
    in[2] = info_of(f[2], make(f[2], "Sample Sans", 400, 1, 0, 0, 0));
    in[3] = info_of(f[3], make(f[3], "Sample Sans", 900, 0, 0, 0, 0));
    in[4] = info_of(f[4], make(f[4], "Wide", 400, 0, 0, 1, 1));
    in[5] = info_of(f[5], make(f[5], "Mono", 400, 0, 1, 0, 0));
    CHECK(!strcmp(in[0].family, "Sample Sans") && in[1].weight == 700 && in[2].italic && in[5].fixed && in[4].layout);
    CHECK(amdt_font_info_covers(&in[0], 'A') && amdt_font_info_covers(&in[0], 'Z') && !amdt_font_info_covers(&in[0], '@'));
    CHECK(amdt_font_info_covers(&in[0], 0x3a1) && !amdt_font_info_covers(&in[0], 0x3a2) && amdt_font_info_covers(&in[0], 0x3a3));
    CHECK(!amdt_font_info_covers(&in[0], 0x1f600) && amdt_font_info_covers(&in[4], 0x1f600) && amdt_font_info_covers(&in[4], 0x1f64f));
    CHECK(amdt_font_families(in, 6, &fam, &n) == AMDT_OK && n == 3);
    CHECK(fam[0].face[AMDT_FONT_REGULAR] == 0 && fam[0].face[AMDT_FONT_BOLD] == 1 && fam[0].face[AMDT_FONT_ITALIC] == 2);
    CHECK(fam[0].face[AMDT_FONT_BOLD_ITALIC] == AMDT_FONT_NONE && fam[1].face[AMDT_FONT_BOLD] == AMDT_FONT_NONE);
    CHECK(amdt_font_family_named(in, fam, n, "SAMPLE sans") == 0 && amdt_font_family_named(in, fam, n, "x") == AMDT_FONT_NONE);
    /* joiner and variation selector need no glyph; e-acute is needed: nobody has it */
    CHECK(amdt_font_needed(text, sizeof(text) - 1, NULL, NULL, &need, &count) == AMDT_OK && count == 5);
    CHECK(need[0] == 0xe9 && need[1] == 0x3a1 && need[2] == 0x3a2 && need[3] == 0x3a3 && need[4] == 0x1f600);
    k = amdt_font_choose(in, fam, n, AMDT_FONT_NONE, need, count, 4, chosen);
    CHECK(k == 1 && chosen[0] == 1); /* Wide: the face and the emoji, and it shapes */
    CHECK(amdt_font_choose(in, fam, n, 1, need, count, 4, chosen) == 1 && chosen[0] == 0); /* faces decide over Mono */
    free(need); free(fam);
    for (k = 0; k < 6; k++) amdt_font_info_clear(&in[k]);
}

static void broken(void)
{
    static unsigned char f[4096], g[4096];
    uint32_t n = make(f, "X", 400, 0, 0, 1, 1), cut, seed = 7, i, ok = 0;
    for (cut = 0; cut < n; cut += 3) { /* every truncation fails or reads something sound */
        memory m = {f, cut};
        amdt_font_info in;
        if (amdt_font_info_read(from_memory, &m, cut, &in) == AMDT_OK) { ok++; amdt_font_info_clear(&in); }
    }
    for (i = 0; i < 20000; i++) { /* changed bytes, under the sanitizers */
        memory m = {g, n};
        amdt_font_info in;
        uint32_t j;
        memcpy(g, f, n);
        for (j = 0; j < 4; j++) { seed = seed * 1103515245u + 12345u; g[(seed >> 8) % n] = (unsigned char)(seed >> 20); }
        if (amdt_font_info_read(from_memory, &m, n, &in) == AMDT_OK) amdt_font_info_clear(&in);
    }
    printf("  truncated files read: %u of %u, 20000 changed files survived\n", ok, n / 3 + 1);
}

static int from_file(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    return !fseek(context, (long)offset, SEEK_SET) && fread(buffer, 1, length, context) == length;
}

/* A directory as the class will see it: families, and which it would take
 * for Greek, Cyrillic, Hebrew, Arabic and Han beside DejaVu or Vera. */
static void directory(const char *path)
{
    static const char sample[] = "\xce\xb1\xce\xb2 \xd0\x96\xd0\xb4 \xd7\x90\xd7\x91 \xd8\xb3\xd9\x84 \xe4\xb8\xad\xe6\x96\x87";
    amdt_font_info *in = NULL;
    amdt_font_family *fam;
    uint32_t n = 0, fn, k, chosen[4], count, *need, primary;
    struct dirent *e;
    DIR *d = opendir(path);
    if (!d) { printf("  %s: not there\n", path); return; }
    while ((e = readdir(d))) {
        char file[1024];
        size_t len = strlen(e->d_name);
        FILE *fp;
        long size;
        if (len < 5 || (strcmp(e->d_name + len - 4, ".ttf") && strcmp(e->d_name + len - 4, ".otf"))) continue;
        snprintf(file, sizeof(file), "%s/%s", path, e->d_name);
        if (!(fp = fopen(file, "rb"))) continue;
        fseek(fp, 0, SEEK_END); size = ftell(fp);
        CHECK((in = realloc(in, (n + 1) * sizeof(*in))) != NULL);
        if (size > 0 && amdt_font_info_read(from_file, fp, (uint32_t)size, &in[n]) == AMDT_OK) n++;
        fclose(fp);
    }
    closedir(d);
    CHECK(amdt_font_families(in, n, &fam, &fn) == AMDT_OK);
    primary = amdt_font_family_named(in, fam, fn, "DejaVu Sans");
    if (primary == AMDT_FONT_NONE) primary = amdt_font_family_named(in, fam, fn, "Bitstream Vera Sans");
    CHECK(amdt_font_needed(sample, sizeof(sample) - 1, NULL, NULL, &need, &count) == AMDT_OK && count == 10);
    if (primary != AMDT_FONT_NONE) { /* what the primary lacks */
        uint32_t j = 0;
        for (k = 0; k < count; k++) if (!amdt_font_info_covers(&in[fam[primary].face[0]], need[k])) need[j++] = need[k];
        count = j;
    }
    k = amdt_font_choose(in, fam, fn, primary, need, count, 4, chosen);
    printf("  %s: %u files, %u families, primary %s, lacks %u of 10; takes", path, n, fn,
           primary == AMDT_FONT_NONE ? "none" : in[fam[primary].face[0]].family, count);
    while (k--) {
        uint32_t f = chosen[k], faces = 0, j;
        for (j = 0; j < AMDT_FONT_FACES; j++) faces += fam[f].face[j] != AMDT_FONT_NONE;
        printf(" [%s, %u faces%s]", in[fam[f].face[0]].family, faces, in[fam[f].face[0]].layout ? ", shapes" : "");
    }
    printf("\n");
    free(need); free(fam);
    for (k = 0; k < n; k++) amdt_font_info_clear(&in[k]);
    free(in);
}

int main(int argc, char **argv)
{
    int i;
    made_up(); printf("PASS made-up files\n");
    broken(); printf("PASS broken files\n");
    for (i = 1; i < argc; i++) directory(argv[i]);
    return 0;
}
