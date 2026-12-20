/* The C allocation functions over exec.library. The static C library has
 * none, and the shared one ties memory to the opener's C context, while a
 * class allocates on one process (the client) and frees on another (layout).
 * AllocVec() memory belongs to no process. */
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <exec/memory.h>
#include <proto/exec.h>

#define HEADER 16 /* keeps the alignment of AllocVec() */

#include <aros/atomic.h>

#include "memory_faults.h"

/* A document must not take the last memory of the system. Larger blocks,
 * which is how everything here grows, are refused while less than an eighth
 * of the memory would stay free. */
#define LARGE_BLOCK (64 * 1024)

volatile ULONG memory_refused;

#ifdef AMDT_TEST_FAULTS
/* The test program's public port tells which allocation from now on fails. */
static BOOL FailNow(void)
{
    struct MemoryFaults *faults;
    BOOL                 fail = FALSE;

    Forbid();
    faults = (struct MemoryFaults *)FindPort(MEMORY_FAULTS_PORT);
    if (faults && faults->countdown > 0 && --faults->countdown == 0)
    {
        faults->hits++;
        fail = TRUE;
    }
    Permit();

    return fail;
}

void MemoryStackUsed(ULONG bytes)
{
    struct MemoryFaults *faults;

    Forbid();
    faults = (struct MemoryFaults *)FindPort(MEMORY_FAULTS_PORT);
    if (faults && faults->stack < bytes)
        faults->stack = bytes;
    Permit();
}

void MemoryCatalogue(void)
{
    struct MemoryFaults *faults;

    Forbid();
    faults = (struct MemoryFaults *)FindPort(MEMORY_FAULTS_PORT);
    if (faults)
        faults->catalogues++;
    Permit();
}

/* What the module has not given back, also seen after it is gone. */
static void Balance(LONG blocks, LONG bytes)
{
    struct MemoryFaults *faults;

    Forbid();
    faults = (struct MemoryFaults *)FindPort(MEMORY_FAULTS_PORT);
    if (faults)
    {
        faults->blocks += blocks;
        faults->bytes  += bytes;
    }
    Permit();
}
#else
#define FailNow() FALSE
#define Balance(blocks, bytes)
#endif

static APTR GetBlock(size_t size, ULONG flags)
{
    APTR block = NULL;

    if (!FailNow() &&
        (size < LARGE_BLOCK || (AvailMem(MEMF_ANY) > size &&
                                AvailMem(MEMF_ANY) - size > AvailMem(MEMF_TOTAL) / 8)))
        block = AllocVec(size, flags);
    if (!block)
    {
        AROS_ATOMIC_INC(memory_refused);
    }
    return block;
}

void *malloc(size_t size)
{
    size_t *p;

    if (size > SIZE_MAX - HEADER)
        return NULL;
    p = GetBlock(size + HEADER, MEMF_ANY);
    if (!p)
        return NULL;
    *p = size;
    Balance(1, size);
    return (char *)p + HEADER;
}

void free(void *memory)
{
    if (memory)
    {
        Balance(-1, -(LONG)*(size_t *)((char *)memory - HEADER));
        FreeVec((char *)memory - HEADER);
    }
}

/* Not written as malloc() plus memset(): the compiler would turn that back
 * into a call to calloc(). */
void *calloc(size_t count, size_t size)
{
    size_t *p;

    if (size && count > (SIZE_MAX - HEADER) / size)
        return NULL;
    p = GetBlock(count * size + HEADER, MEMF_ANY | MEMF_CLEAR);
    if (!p)
        return NULL;
    *p = count * size;
    Balance(1, count * size);
    return (char *)p + HEADER;
}

void *realloc(void *memory, size_t size)
{
    size_t old;
    void  *p;

    if (!memory)
        return malloc(size);
    old = *(size_t *)((char *)memory - HEADER);
    p = malloc(size);
    if (!p)
        return NULL;
    memcpy(p, memory, old < size ? old : size);
    free(memory);
    return p;
}

/* Those of stdc.library allocate from a pool of the program that opened it,
 * which free() above must not see. */
char *strndup(const char *text, size_t length)
{
    const char *end = memchr(text, 0, length);
    char       *copy;

    if (end)
        length = end - text;
    copy = malloc(length + 1);
    if (copy)
    {
        memcpy(copy, text, length);
        copy[length] = 0;
    }
    return copy;
}

char *strdup(const char *text)
{
    return strndup(text, strlen(text));
}
