/* The C and C++ runtime functions that the graphics libraries refer to and
 * that must not come from posixc.library, png.library or libstdc++.
 *
 * posixc.library has one base for each process. A class is loaded by one
 * process, runs on many and is unloaded by any of them: the base that it
 * opened is that of the first, and closing it on another process takes the C
 * library away from that program. png.library and z.library open
 * posixc.library too. stdc.library has one base for each opener, which is
 * right for a class, and is linked as usual.
 *
 * None of these functions does anything that this class needs: fonts come
 * from memory, there are no files, streams or PNG. As they make no DOS
 * calls, the libraries can also run on input.device. The link fails if
 * a library starts to use another one: look at it before adding it here. */
#include <stdlib.h>

#include <exec/types.h>
#include <aros/debug.h>

#include "libc.h"

/* Defined under their link names, as the headers map some to others. */
#define NAMED(result, name, arguments) \
    result module_##name arguments __asm__(#name); \
    result module_##name arguments

/* ---- functions that report failure, or that there is nothing ---- */

#define NONE(name) NAMED(IPTR, name, (void)) { return 0; }
#define FAIL(name, value) NAMED(int, name, (void)) { return value; }

NONE(__posixc_fopen) NONE(__posixc_tmpfile) NONE(__posixc_getenv) NONE(__posixc_getstderr)
NONE(__posixc_fread) NONE(__posixc_fwrite) NONE(__posixc_ferror)
FAIL(__posixc_feof, 1) FAIL(__posixc_fclose, -1) FAIL(__posixc_fflush, 0) FAIL(__posixc_fputc, -1)
NONE(__posixc_fprintf) NONE(__posixc_vfprintf) NONE(__posixc_printf) NONE(__posixc_vprintf)
NONE(__posixc_putchar) NONE(__posixc_rewind)
FAIL(fcntl, -1) FAIL(fileno, -1) FAIL(gettimeofday, -1)
NONE(ctime_r) NONE(gmtime_r) NONE(localtime_r)
NONE(pthread_mutex_lock) NONE(pthread_mutex_unlock) /* render_lock, see view.c */

/* There is the "C" locale only. */
NONE(newlocale) NONE(freelocale)
NAMED(double, strtod_l, (const char *text, char **end, void *locale)) { return strtod(text, end); }

/* Compressed fonts and PNG glyphs: the font counts as unusable. */
#define Z_VERSION_ERROR (-6)
FAIL(inflateInit2_, Z_VERSION_ERROR) FAIL(deflateInit_, Z_VERSION_ERROR)
NONE(png_create_read_struct) NONE(png_create_write_struct)

/* ---- functions that cannot be reached ---- */

static void __attribute__((noreturn)) Stop(const char *what)
{
    bug("[markdown.datatype] %s\n", what);
    __builtin_trap();
}

#define NEVER(name) NAMED(void, name, (void)) { Stop(#name); }

NEVER(inflate) NEVER(inflateEnd) NEVER(inflateReset) NEVER(deflate) NEVER(deflateEnd)
NEVER(png_create_info_struct) NEVER(png_destroy_read_struct) NEVER(png_destroy_write_struct)
NEVER(png_error) NEVER(png_get_IHDR) NEVER(png_get_error_ptr) NEVER(png_get_io_ptr) NEVER(png_get_valid)
NEVER(png_read_end) NEVER(png_read_image) NEVER(png_read_info) NEVER(png_read_update_info)
NEVER(png_set_IHDR) NEVER(png_set_bKGD) NEVER(png_set_expand_gray_1_2_4_to_8) NEVER(png_set_filler)
NEVER(png_set_gray_to_rgb) NEVER(png_set_interlace_handling) NEVER(png_set_longjmp_fn)
NEVER(png_set_packing) NEVER(png_set_packswap) NEVER(png_set_palette_to_rgb) NEVER(png_set_read_fn)
NEVER(png_set_read_user_transform_fn) NEVER(png_set_strip_16) NEVER(png_set_swap)
NEVER(png_set_tRNS_to_alpha) NEVER(png_set_write_fn) NEVER(png_set_write_user_transform_fn)
NEVER(png_write_end) NEVER(png_write_image) NEVER(png_write_info)

NAMED(void, __assert, (const char *what)) { Stop(what); }

/* std::__throw_system_error(int), from std::mutex. With libstdc++'s comes its
 * exception handling, which keeps 72704 bytes for ever. */
NEVER(_ZSt20__throw_system_errori)

/* ---- destructors of C++ statics: HarfBuzz frees its tables there ---- */

struct Destructor
{
    struct Destructor *next;
    void             (*run)(void *);
    void              *object;
};

static struct Destructor *destructors;

/* Called with render_lock held, as all of HarfBuzz. */
NAMED(int, __cxa_atexit, (void (*run)(void *), void *object, void *dso))
{
    struct Destructor *d = malloc(sizeof(*d));

    if (!d)
        return -1;
    d->run      = run;
    d->object   = object;
    d->next     = destructors;
    destructors = d;
    return 0;
}

void RunDestructors(void)
{
    struct Destructor *d;

    while ((d = destructors))
    {
        destructors = d->next;
        d->run(d->object);
        free(d);
    }
}
