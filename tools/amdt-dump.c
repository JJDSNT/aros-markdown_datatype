/* Host-only diagnostic CLI; the core itself uses no file I/O. */
#include "amdt.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>

static void json_view(amdt_view s)
{
    size_t i;
    putchar('"');
    for (i = 0; i < s.length; i++) {
        unsigned char c = (unsigned char)s.data[i];
        if (c == '"' || c == '\\') { putchar('\\'); putchar(c); }
        else if (c < 32) printf("\\u%04x", (unsigned)c);
        else putchar(c);
    }
    putchar('"');
}

static void index_json(uint32_t i)
{
    if (i == AMDT_NONE) fputs("null", stdout);
    else printf("%" PRIu32, i);
}

/* The buffer follows the input: the parser's limit may be no limit at all. */
static unsigned char *read_all(FILE *f, size_t *length)
{
    unsigned char *data = NULL, *grown;
    size_t used = 0, size = 0;
    for (;;) {
        if (used == size) {
            size = size ? size * 2 : 65536;
            grown = size > used ? realloc(data, size) : NULL;
            if (!grown) break;
            data = grown;
        }
        used += fread(data + used, 1, size - used, f);
        if (ferror(f)) break;
        if (feof(f)) { *length = used; return data; }
    }
    free(data);
    return NULL;
}

int main(int argc, char **argv)
{
    FILE *f;
    unsigned char *data;
    size_t length;
    amdt_options o;
    amdt_document *doc = NULL;
    amdt_status s;
    uint32_t i;
    int arg = 1;
    amdt_options_init(&o);
    if (arg < argc && strcmp(argv[arg], "--gfm") == 0) { o.gfm = 1; arg++; }
    if (arg < argc && strcmp(argv[arg], "--footnotes") == 0) { o.footnotes = 1; arg++; }
    if (argc - arg != 1) {
        fputs("Usage: amdt-dump [--gfm] file-or--\n", stderr);
        return 2;
    }
    f = strcmp(argv[arg], "-") == 0 ? stdin : fopen(argv[arg], "rb");
    if (!f) { perror(argv[arg]); return 2; }
    data = read_all(f, &length);
    if (!data) {
        fputs("Read failed\n", stderr);
        if (f != stdin) fclose(f);
        return 2;
    }
    if (f != stdin) fclose(f);
    s = amdt_parse(data, length, &o, &doc);
    free(data);
    if (s != AMDT_OK) { fprintf(stderr, "%s\n", amdt_status_name(s)); return 1; }
    printf("{\"source_bytes\":%zu,\"nodes\":[", amdt_source(doc).length);
    for (i = 0; i < amdt_node_count(doc); i++) {
        const amdt_node *n = amdt_get_node(doc, i);
        if (i) putchar(',');
        printf("{\"id\":%" PRIu32 ",\"kind\":\"%s\",\"parent\":", i, amdt_kind_name(n->kind));
        index_json(n->parent);
        fputs(",\"first_child\":", stdout); index_json(n->first_child);
        fputs(",\"next_sibling\":", stdout); index_json(n->next_sibling);
        fputs(",\"text\":", stdout); json_view(amdt_string(doc, n->text));
        fputs(",\"target\":", stdout); json_view(amdt_string(doc, n->target));
        fputs(",\"title\":", stdout); json_view(amdt_string(doc, n->title));
        fputs(",\"info\":", stdout); json_view(amdt_string(doc, n->info));
        printf(",\"heading_level\":%" PRIu32 ",\"ordered_start\":%" PRIu32
               ",\"table_columns\":%" PRIu32 ",\"head_rows\":%" PRIu32 ",\"body_rows\":%" PRIu32
               ",\"alignment\":%u,\"task\":%u,\"marker\":%u,\"tight\":%u,\"autolink\":%u"
               ",\"task_source_offset\":",
               n->heading_level, n->ordered_start, n->table_columns, n->head_rows, n->body_rows,
               (unsigned)n->alignment, (unsigned)n->task, (unsigned)n->marker,
               (unsigned)n->tight, (unsigned)n->autolink);
        index_json(n->task_source_offset);
        if (n->footnote) { fputs(",\"leads_to\":", stdout); index_json(n->leads_to); }
        putchar('}');
    }
    puts("]}");
    amdt_free(doc);
    return ferror(stdout) ? 1 : 0;
}
