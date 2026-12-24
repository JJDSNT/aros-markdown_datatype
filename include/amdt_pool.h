#ifndef AMDT_POOL_H
#define AMDT_POOL_H
#include "amdt.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Memory for layouts made one after another: what one gives back serves the
 * next, instead of going through the system, where on classic AROS a call can
 * take a millisecond. One task at a time. Must stay where it is while in use. */
#define AMDT_POOL_CLASSES 40u
typedef struct {
    void *spare[AMDT_POOL_CLASSES];
    size_t bytes; /* that are spare */
} amdt_pool; /* starts as zeros */
amdt_allocator amdt_pool_allocator(amdt_pool *pool);
/* Gives back what is spare; what is still in use must be released later, and
 * then this called again. */
void amdt_pool_trim(amdt_pool *pool);
#ifdef __cplusplus
}
#endif
#endif
