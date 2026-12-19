#ifndef AMDT_GROW_H
#define AMDT_GROW_H
/* Private growable-array step. Capacity doubles up to the caller's budget;
 * the byte count is checked against size_t, which is 32 bits on m68k. */
#include "amdt.h"
#include <stdlib.h>
static inline amdt_status amdt_grow(void *array,uint32_t *capacity,uint32_t count,
                                    uint32_t budget,size_t element)
{
    void **slot=array,*p;
    uint32_t cap=*capacity;
    if(count>=budget) return AMDT_LIMIT;
    if(count<cap) return AMDT_OK;
    cap=cap?(cap>budget/2u?budget:cap*2u):(budget<16u?budget:16u);
    if(cap>SIZE_MAX/element) {
        cap=count+1u;
        if(cap>SIZE_MAX/element) return AMDT_OUT_OF_MEMORY;
    }
    p=realloc(*slot,(size_t)cap*element);
    if(!p) return AMDT_OUT_OF_MEMORY;
    *slot=p; *capacity=cap; return AMDT_OK;
}
#endif
