#ifndef MEMORY_FAULTS_H
#define MEMORY_FAULTS_H

#include <exec/ports.h>

/* Allocations refused since the module was loaded. Libraries that hide a
 * lack of memory (HarfBuzz) are caught by watching it. */
extern volatile ULONG memory_refused;

/* Test module only, from here on. */
void MemoryStackUsed(ULONG bytes);
void MemoryCatalogue(void); /* a try to read the font catalogue */

#define MEMORY_FAULTS_PORT "amdt.faults"

struct MemoryFaults
{
    struct MsgPort port;
    LONG           countdown; /* the allocation that fails, 0 = none */
    LONG           hits;
    LONG           blocks, bytes; /* allocated minus freed */
    ULONG          stack; /* most stack a view operation used */
    ULONG          catalogues; /* tries to read the font catalogue */
};

#endif
