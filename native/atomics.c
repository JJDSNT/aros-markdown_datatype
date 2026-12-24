/* Atomic operations for the graphics libraries on m68k. Nothing elsewhere.
 *
 * GCC calls __atomic_*_4 there, which no library of the SDK has. Cairo calls
 * __sync_*_4, which libgcc has but wrongly: aros-atomic.c in the GCC patches
 * of AROS compares what CAS returns with the new value and not with the old
 * one, so an exchange that succeeded is tried again without end. CAS does not
 * exist on a 68000 either.
 *
 * One processor, and no interrupt uses the libraries, so it is enough that no
 * other task runs in between. These come before libgcc when linking. */
#ifdef __mc68000__
#include <proto/exec.h>

static ULONG Exchange(volatile ULONG *at, ULONG expected, ULONG wanted)
{
    ULONG old;

    Forbid();
    old = *at;
    if (old == expected)
        *at = wanted;
    Permit();
    return old;
}

static ULONG Add(volatile ULONG *at, ULONG more)
{
    ULONG old;

    Forbid();
    old = *at;
    *at = old + more;
    Permit();
    return old;
}

/* Defined under their link names: the compiler knows the plain ones. */
#define NAMED(result, name, arguments) \
    result amdt_##name arguments __asm__(#name); \
    result amdt_##name arguments

NAMED(ULONG, __atomic_fetch_add_4, (volatile ULONG *at, ULONG more, int order))
{
    (void)order;
    return Add(at, more);
}

NAMED(ULONG, __atomic_fetch_sub_4, (volatile ULONG *at, ULONG less, int order))
{
    (void)order;
    return Add(at, -less);
}

NAMED(int, __atomic_compare_exchange_4, (volatile ULONG *at, ULONG *expected, ULONG wanted, int success, int failure))
{
    ULONG old = Exchange(at, *expected, wanted);

    (void)success; (void)failure;
    if (old == *expected)
        return 1;
    *expected = old;
    return 0;
}

NAMED(ULONG, __sync_fetch_and_add_4, (volatile ULONG *at, ULONG more))
{
    return Add(at, more);
}

NAMED(ULONG, __sync_val_compare_and_swap_4, (volatile ULONG *at, ULONG expected, ULONG wanted))
{
    return Exchange(at, expected, wanted);
}

NAMED(int, __sync_bool_compare_and_swap_4, (volatile ULONG *at, ULONG expected, ULONG wanted))
{
    return Exchange(at, expected, wanted) == expected;
}
#else
typedef int amdt_nothing_here;
#endif
