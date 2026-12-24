#include "amdt_pool.h"

#include <stdlib.h>
#include <string.h>

/* Four sizes for each power of two, from 64 bytes to 56 KB. Larger blocks are
 * rare and go straight to the system. */
typedef union head {
    struct { union head *next; size_t size; uint32_t class_; } s;
    long double align;
} head;

static uint32_t class_of(size_t n, size_t *size)
{
    uint32_t i;
    for (i = 0; i < AMDT_POOL_CLASSES; ++i) {
        *size = ((size_t)4 + (i & 3u)) << (4 + i / 4);
        if (n <= *size) return i;
    }
    *size = n;
    return i;
}

static void *pool_allocate(void *context, size_t n)
{
    amdt_pool *pool = context;
    size_t size;
    uint32_t c = class_of(n, &size);
    head *h;
    if (c < AMDT_POOL_CLASSES && (h = pool->spare[c])) { pool->spare[c] = h->s.next; pool->bytes -= h->s.size; return h + 1; }
    if (size > SIZE_MAX - sizeof(*h) || !(h = malloc(sizeof(*h) + size))) return NULL;
    h->s.size = size; h->s.class_ = c;
    return h + 1;
}

static void pool_release(void *context, void *p)
{
    amdt_pool *pool = context;
    head *h = p;
    if (!p) return;
    --h;
    if (h->s.class_ >= AMDT_POOL_CLASSES) { free(h); return; }
    h->s.next = pool->spare[h->s.class_]; pool->spare[h->s.class_] = h;
    pool->bytes += h->s.size;
}

static void *pool_resize(void *context, void *p, size_t n)
{
    void *q;
    size_t had;
    if (!p) return pool_allocate(context, n);
    had = ((head *)p)[-1].s.size;
    if (n <= had) return p;
    if (!(q = pool_allocate(context, n))) return NULL;
    memcpy(q, p, had);
    pool_release(context, p);
    return q;
}

amdt_allocator amdt_pool_allocator(amdt_pool *pool)
{
    amdt_allocator a;
    memset(&a, 0, sizeof(a));
    a.context = pool; a.allocate = pool_allocate; a.resize = pool_resize; a.release = pool_release;
    return a;
}

void amdt_pool_trim(amdt_pool *pool)
{
    uint32_t i;
    for (i = 0; i < AMDT_POOL_CLASSES; ++i)
        while (pool->spare[i]) { head *h = pool->spare[i]; pool->spare[i] = h->s.next; free(h); }
    pool->bytes = 0;
}
