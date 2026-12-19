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

#ifdef AMDT_TEST_FAULTS
/* Test module only: the test program's public port tells which allocation
 * from now on fails. */
#include "memory_faults.h"

static APTR GetBlock(size_t size, ULONG flags)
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

    return fail ? NULL : AllocVec(size, flags);
}
#else
#define GetBlock(size, flags) AllocVec(size, flags)
#endif

void *malloc(size_t size)
{
    size_t *p;

    if (size > SIZE_MAX - HEADER)
        return NULL;
    p = GetBlock(size + HEADER, MEMF_ANY);
    if (!p)
        return NULL;
    *p = size;
    return (char *)p + HEADER;
}

void free(void *memory)
{
    if (memory)
        FreeVec((char *)memory - HEADER);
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
