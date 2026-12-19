#ifndef MEMORY_FAULTS_H
#define MEMORY_FAULTS_H

#include <exec/ports.h>

#define MEMORY_FAULTS_PORT "amdt.faults"

struct MemoryFaults
{
    struct MsgPort port;
    LONG           countdown; /* the allocation that fails, 0 = none */
    LONG           hits;
};

#endif
