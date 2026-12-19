#ifndef MARKDOWN_LIBC_H
#define MARKDOWN_LIBC_H

/* Frees what the C++ code of the module allocated once for its whole life.
 * Nothing of it may be used afterwards. */
void RunDestructors(void);

#endif
