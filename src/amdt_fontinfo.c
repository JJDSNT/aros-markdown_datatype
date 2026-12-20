#include "amdt_fontinfo.h"

#include <stdlib.h>
#include <string.h>

#define TABLE_LIMIT  (4u << 20) /* of one table that is read whole */
#define RANGE_LIMIT  65536u

static uint16_t u16(const unsigned char *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static uint32_t u32(const unsigned char *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

typedef struct { uint32_t offset, length; } table;

/* A table read whole, or NULL with *status set when it cannot be. */
static unsigned char *load(amdt_font_reader read, void *context, uint32_t size, table t, amdt_status *status)
{
    unsigned char *p;
    if (!t.length) return NULL;
    if (t.length > TABLE_LIMIT || t.offset > size || t.length > size - t.offset) { *status = AMDT_INVALID_ARGUMENT; return NULL; }
    if (!(p = malloc(t.length))) { *status = AMDT_OUT_OF_MEMORY; return NULL; }
    if (!read(context, t.offset, p, t.length)) { free(p); *status = AMDT_INVALID_ARGUMENT; return NULL; }
    return p;
}

typedef struct { amdt_font_range *r; uint32_t n, cap; int full; } ranges;

static int add(ranges *s, uint32_t first, uint32_t last)
{
    if (first > last || first > 0x10ffffu) return 1;
    if (last > 0x10ffffu) last = 0x10ffffu;
    if (s->n && s->r[s->n - 1].last + 1 >= first && s->r[s->n - 1].first <= first) {
        if (last > s->r[s->n - 1].last) s->r[s->n - 1].last = last;
        return 1;
    }
    if (s->n == s->cap) {
        amdt_font_range *g;
        uint32_t cap = s->cap ? 2 * s->cap : 64;
        if (cap > RANGE_LIMIT) { s->full = 1; return 1; }
        if (!(g = realloc(s->r, cap * sizeof(*g)))) return 0;
        s->r = g; s->cap = cap;
    }
    s->r[s->n].first = first; s->r[s->n].last = last; s->n++;
    return 1;
}

static int by_first(const void *a, const void *b)
{
    const amdt_font_range *x = a, *y = b;
    return x->first < y->first ? -1 : x->first > y->first;
}

/* Sort and merge what touches. */
static void merge(ranges *s)
{
    uint32_t i, k = 0;
    if (!s->n) return;
    qsort(s->r, s->n, sizeof(*s->r), by_first);
    for (i = 1; i < s->n; i++) {
        if (s->r[i].first <= s->r[k].last + 1) { if (s->r[i].last > s->r[k].last) s->r[k].last = s->r[i].last; }
        else s->r[++k] = s->r[i];
    }
    s->n = k + 1;
}

/* Format 4: segments, with the glyph of each character where the font maps
 * through its array; a glyph 0 there means none. */
static int format4(const unsigned char *t, uint32_t len, ranges *s)
{
    uint32_t segs, i;
    if (len < 14) return 0;
    if (u16(t + 2) < len) len = u16(t + 2);
    segs = u16(t + 6) / 2u;
    if (16u + 8u * segs > len) return 0;
    for (i = 0; i < segs; i++) {
        uint32_t end = u16(t + 14 + 2 * i), start = u16(t + 16 + 2 * segs + 2 * i);
        uint16_t delta = u16(t + 16 + 4 * segs + 2 * i);
        uint32_t ro_at = 16 + 6 * segs + 2 * i, ro = u16(t + ro_at), c;
        if (start > end || start == 0xffff) continue;
        if (!ro) { /* at most one character lands on glyph 0 */
            uint32_t none = (0x10000u - delta) & 0xffffu;
            if (none < start || none > end) { if (!add(s, start, end)) return -1; }
            else if ((none > start && !add(s, start, none - 1)) || (none < end && !add(s, none + 1, end))) return -1;
            continue;
        }
        for (c = start; c <= end; c++) {
            uint32_t at = ro_at + ro + 2 * (c - start);
            if (at + 2 > len) break;
            if (u16(t + at) && !add(s, c, c)) return -1;
        }
    }
    return 1;
}

static int format12(const unsigned char *t, uint32_t len, ranges *s)
{
    uint32_t groups, i;
    if (len < 16) return 0;
    if (u32(t + 4) < len) len = u32(t + 4);
    groups = u32(t + 12);
    if (groups > (len - 16) / 12) return 0;
    for (i = 0; i < groups; i++) {
        const unsigned char *g = t + 16 + 12 * i;
        uint32_t first = u32(g), last = u32(g + 4);
        if (!u32(g + 8)) first++; /* its first character has no glyph */
        if (first <= last && !add(s, first, last)) return -1;
    }
    return 1;
}

/* The Unicode map: full repertoire first, else the basic plane. */
static amdt_status cmap(const unsigned char *t, uint32_t len, ranges *s)
{
    uint32_t n, i, best = 0, best_rank = 0;
    if (len < 4) return AMDT_INVALID_ARGUMENT;
    n = u16(t + 2);
    if (4u + 8u * n > len) return AMDT_INVALID_ARGUMENT;
    for (i = 0; i < n; i++) {
        uint32_t platform = u16(t + 4 + 8 * i), encoding = u16(t + 6 + 8 * i), at = u32(t + 8 + 8 * i), rank = 0, format;
        if (at + 2 > len) continue;
        format = u16(t + at);
        if (format == 12 && ((platform == 3 && encoding == 10) || platform == 0)) rank = 3;
        else if (format == 4 && ((platform == 3 && (encoding == 1 || encoding == 0)) || platform == 0)) rank = 2;
        if (rank > best_rank) { best_rank = rank; best = at; }
    }
    if (!best_rank) return AMDT_INVALID_ARGUMENT;
    switch (best_rank == 3 ? format12(t + best, len - best, s) : format4(t + best, len - best, s)) {
    case 1: break;
    case 0: return AMDT_INVALID_ARGUMENT;
    default: return AMDT_OUT_OF_MEMORY;
    }
    merge(s);
    return AMDT_OK;
}

/* Family name: typographic (16) before legacy (1); Windows English before
 * other Windows, Unicode, then Macintosh Roman. Non-ASCII becomes '?'. */
static void family_name(const unsigned char *t, uint32_t len, char *out, size_t size)
{
    uint32_t n, base, i, best = 0, rank = 0;
    out[0] = 0;
    if (len < 6) return;
    n = u16(t + 2); base = u16(t + 4);
    if (6u + 12u * n > len) return;
    for (i = 0; i < n; i++) {
        const unsigned char *r = t + 6 + 12 * i;
        uint32_t platform = u16(r), encoding = u16(r + 2), language = u16(r + 4), id = u16(r + 6), k = 0;
        if (id != 1 && id != 16) continue;
        if (platform == 3 && (encoding == 1 || encoding == 10)) k = language == 0x409 ? 4 : 3;
        else if (platform == 0) k = 2;
        else if (platform == 1 && encoding == 0) k = 1;
        if (k && id == 16) k += 4;
        if (k > rank) { rank = k; best = i; }
    }
    if (rank) {
        const unsigned char *r = t + 6 + 12 * best;
        uint32_t length = u16(r + 8), at = base + u16(r + 10), j, o = 0;
        int wide = u16(r) != 1;
        if (at > len || length > len - at) return;
        for (j = 0; j + (wide ? 1u : 0u) < length && o + 1 < size; j += wide ? 2 : 1) {
            uint32_t c = wide ? u16(t + at + j) : t[at + j];
            out[o++] = c >= 0x20 && c < 0x7f ? (char)c : '?';
        }
        out[o] = 0;
    }
}

/* The tables wanted are usually close together: one read for all of them,
 * fewer calls into the file system. */
/* The tables wanted are usually close together: one read for all of them
 * means fewer calls into the file system. Anything else is read as asked. */
#define SPAN_LIMIT (256u << 10)
typedef struct { amdt_font_reader read; void *context; unsigned char *bytes; uint32_t first, end; } span;

static int from_span(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    const span *s = context;
    if (s->bytes && offset >= s->first && offset <= s->end && length <= s->end - offset) {
        memcpy(buffer, s->bytes + (offset - s->first), length);
        return 1;
    }
    return s->read(s->context, offset, buffer, length);
}

amdt_status amdt_font_info_read(amdt_font_reader read, void *context, uint32_t size, amdt_font_info *out)
{
    unsigned char head[12], *dir = NULL, *t;
    table want[5] = {{0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}}; /* cmap, name, OS/2, head, post */
    static const char tags[5][5] = {"cmap", "name", "OS/2", "head", "post"};
    amdt_status status = AMDT_OK;
    ranges s = {NULL, 0, 0, 0};
    span sp;
    uint32_t n, i, k, version;
    if (!out) return AMDT_INVALID_ARGUMENT;
    memset(out, 0, sizeof(*out));
    if (!read || size < 12 || !read(context, 0, head, 12)) return AMDT_INVALID_ARGUMENT;
    version = u32(head);
    if (version != 0x00010000u && version != 0x4f54544fu && version != 0x74727565u) return AMDT_INVALID_ARGUMENT;
    n = u16(head + 4);
    if (!n || 12u + 16u * n > size) return AMDT_INVALID_ARGUMENT;
    if (!(dir = malloc(16u * n))) return AMDT_OUT_OF_MEMORY;
    if (!read(context, 12, dir, 16u * n)) { free(dir); return AMDT_INVALID_ARGUMENT; }
    for (i = 0; i < n; i++) {
        const unsigned char *r = dir + 16 * i;
        for (k = 0; k < 5; k++)
            if (!memcmp(r, tags[k], 4)) { want[k].offset = u32(r + 8); want[k].length = u32(r + 12); }
        if (!memcmp(r, "GSUB", 4) || !memcmp(r, "GPOS", 4)) out->layout = 1;
    }
    free(dir);

    sp.read = read; sp.context = context; sp.bytes = NULL; sp.first = UINT32_MAX; sp.end = 0;
    for (k = 0; k < 5; k++)
        if (want[k].length && want[k].offset <= size && want[k].length <= size - want[k].offset) {
            if (want[k].offset < sp.first) sp.first = want[k].offset;
            if (want[k].offset + want[k].length > sp.end) sp.end = want[k].offset + want[k].length;
        }
    if (sp.first < sp.end && sp.end - sp.first <= SPAN_LIMIT && (sp.bytes = malloc(sp.end - sp.first)) &&
        !read(context, sp.first, sp.bytes, sp.end - sp.first)) { free(sp.bytes); sp.bytes = NULL; }

    out->size = size;
    out->weight = 400;
    if ((t = load(from_span, &sp, size, want[3], &status))) {
        if (want[3].length >= 46) { out->weight = u16(t + 44) & 1 ? 700 : 400; out->italic = (u16(t + 44) & 2) != 0; }
        free(t);
    }
    if ((t = load(from_span, &sp, size, want[2], &status))) {
        if (want[2].length >= 64) {
            uint32_t w = u16(t + 4), sel = u16(t + 62);
            if (w >= 100 && w <= 1000) out->weight = (uint16_t)(w > 900 ? 900 : w);
            out->italic = (sel & 0x201u) != 0;
        }
        free(t);
    }
    if ((t = load(from_span, &sp, size, want[4], &status))) {
        if (want[4].length >= 16) out->fixed = u32(t + 12) != 0;
        free(t);
    }
    if ((t = load(from_span, &sp, size, want[1], &status))) {
        family_name(t, want[1].length, out->family, sizeof(out->family));
        free(t);
    }
    if (status == AMDT_OK && !want[0].length) status = AMDT_INVALID_ARGUMENT;
    if (status == AMDT_OK && (t = load(from_span, &sp, size, want[0], &status))) {
        status = cmap(t, want[0].length, &s);
        free(t);
    }
    free(sp.bytes);
    if (status == AMDT_OK && !out->family[0]) status = AMDT_INVALID_ARGUMENT;
    if (status != AMDT_OK) { free(s.r); memset(out, 0, sizeof(*out)); return status; }
    out->ranges = s.r; out->range_count = s.n;
    return AMDT_OK;
}

void amdt_font_info_clear(amdt_font_info *info)
{
    if (!info) return;
    free(info->ranges);
    memset(info, 0, sizeof(*info));
}

int amdt_font_info_covers(const amdt_font_info *info, uint32_t c)
{
    uint32_t lo = 0, hi;
    if (!info) return 0;
    hi = info->range_count;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        if (c < info->ranges[mid].first) hi = mid;
        else if (c > info->ranges[mid].last) lo = mid + 1;
        else return 1;
    }
    return 0;
}

static int same_name(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        char x = *a >= 'A' && *a <= 'Z' ? (char)(*a + 32) : *a, y = *b >= 'A' && *b <= 'Z' ? (char)(*b + 32) : *b;
        if (x != y) return 0;
    }
    return *a == *b;
}

/* How far a face is from what a slot wants; larger is worse, ~0u unusable. */
static uint32_t distance(const amdt_font_info *f, uint32_t slot)
{
    int bold = slot == AMDT_FONT_BOLD || slot == AMDT_FONT_BOLD_ITALIC, italic = slot >= AMDT_FONT_ITALIC;
    uint32_t want = bold ? 700 : 400;
    if (!f->italic != !italic) return ~0u;
    if (bold ? f->weight < 600 : f->weight >= 600) return ~0u;
    return f->weight > want ? f->weight - want : want - f->weight + 1; /* lighter loses a tie */
}

amdt_status amdt_font_families(const amdt_font_info *infos, uint32_t count, amdt_font_family **out, uint32_t *family_count)
{
    amdt_font_family *f;
    uint32_t i, j, k, n = 0;
    if (!out || !family_count || (count && !infos)) return AMDT_INVALID_ARGUMENT;
    *out = NULL; *family_count = 0;
    if (!count) return AMDT_OK;
    if (!(f = malloc(count * sizeof(*f)))) return AMDT_OUT_OF_MEMORY;
    for (i = 0; i < count; i++) {
        for (j = 0; j < i && !same_name(infos[j].family, infos[i].family); j++);
        if (j < i) continue; /* the family was met already */
        for (k = 0; k < AMDT_FONT_FACES; k++) {
            uint32_t best = AMDT_FONT_NONE, d = ~0u, m;
            for (m = i; m < count; m++) {
                uint32_t e;
                if (!same_name(infos[m].family, infos[i].family)) continue;
                e = distance(&infos[m], k);
                if (e < d) { d = e; best = m; }
            }
            f[n].face[k] = best;
        }
        if (f[n].face[AMDT_FONT_REGULAR] != AMDT_FONT_NONE) n++;
    }
    *out = f; *family_count = n;
    return AMDT_OK;
}

uint32_t amdt_font_family_named(const amdt_font_info *infos, const amdt_font_family *families,
                                uint32_t family_count, const char *name)
{
    uint32_t i;
    for (i = 0; infos && families && name && i < family_count; i++)
        if (same_name(infos[families[i].face[AMDT_FONT_REGULAR]].family, name)) return i;
    return AMDT_FONT_NONE;
}

static int no_glyph(uint32_t c)
{
    return c < 0x20 || (c >= 0x7f && c < 0xa0) || c == 0xad || (c >= 0x200b && c <= 0x200f) ||
           (c >= 0x2028 && c <= 0x202e) || (c >= 0x2060 && c <= 0x206f) || (c >= 0xfe00 && c <= 0xfe0f) ||
           c == 0xfeff || (c >= 0xe0000 && c <= 0xe0fff) || (c >= 0xd800 && c <= 0xdfff);
}

static int by_value(const void *a, const void *b)
{
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return x < y ? -1 : x > y;
}

amdt_status amdt_font_needed(const char *utf8, size_t length, int (*covered)(void *, uint32_t), void *context,
                             uint32_t **out, uint32_t *count)
{
    const unsigned char *p = (const unsigned char *)utf8;
    uint32_t *v = NULL, n = 0, cap = 0, i, k;
    size_t at = 0;
    if (!out || !count || (length && !utf8)) return AMDT_INVALID_ARGUMENT;
    *out = NULL; *count = 0;
    while (at < length) {
        uint32_t c = p[at], len = c < 0x80 ? 1 : c >= 0xf0 ? 4 : c >= 0xe0 ? 3 : c >= 0xc0 ? 2 : 0, j;
        if (!len || len > length - at) { at++; continue; }
        if (len > 1) {
            c &= 0x3fu >> (len - 1);
            for (j = 1; j < len && (p[at + j] & 0xc0) == 0x80; j++) c = c << 6 | (p[at + j] & 0x3f);
            if (j < len) { at++; continue; }
        }
        at += len;
        if (c < 0x80 || no_glyph(c) || (covered && covered(context, c))) continue;
        if (n == cap) {
            uint32_t *g = realloc(v, (cap = cap ? 2 * cap : 256) * sizeof(*v));
            if (!g) { free(v); return AMDT_OUT_OF_MEMORY; }
            v = g;
        }
        v[n++] = c;
    }
    if (n) {
        qsort(v, n, sizeof(*v), by_value);
        for (i = 1, k = 0; i < n; i++) if (v[i] != v[k]) v[++k] = v[i];
        n = k + 1;
    }
    *out = v; *count = n;
    return AMDT_OK;
}

uint32_t amdt_font_choose(const amdt_font_info *infos, const amdt_font_family *families, uint32_t family_count,
                          uint32_t skip, const uint32_t *needed, uint32_t needed_count, uint32_t limit, uint32_t *chosen)
{
    unsigned char *done;
    uint32_t n = 0, f, i;
    if (!infos || !families || !needed || !needed_count || !chosen || !limit) return 0;
    if (!(done = calloc(needed_count, 1))) return 0;
    while (n < limit) {
        uint32_t best = AMDT_FONT_NONE, gain = 0, faces = 0, size = 0;
        for (f = 0; f < family_count; f++) {
            const amdt_font_info *r = &infos[families[f].face[AMDT_FONT_REGULAR]];
            uint32_t g = 0, k, fs = 0, sz = 0;
            int better;
            if (f == skip) continue;
            for (i = 0; i < n && chosen[i] != f; i++);
            if (i < n) continue;
            for (i = 0; i < needed_count; i++) if (!done[i] && amdt_font_info_covers(r, needed[i])) g++;
            if (!g) continue;
            for (k = 0; k < AMDT_FONT_FACES; k++)
                if (families[f].face[k] != AMDT_FONT_NONE) { fs++; sz += infos[families[f].face[k]].size; }
            better = best == AMDT_FONT_NONE || g > gain ||
                     (g == gain && (r->layout > infos[families[best].face[AMDT_FONT_REGULAR]].layout ||
                      (r->layout == infos[families[best].face[AMDT_FONT_REGULAR]].layout &&
                       (fs > faces || (fs == faces && sz < size)))));
            if (better) { best = f; gain = g; faces = fs; size = sz; }
        }
        if (best == AMDT_FONT_NONE) break;
        for (i = 0; i < needed_count; i++)
            if (!done[i] && amdt_font_info_covers(&infos[families[best].face[AMDT_FONT_REGULAR]], needed[i])) done[i] = 1;
        chosen[n++] = best;
    }
    free(done);
    return n;
}
