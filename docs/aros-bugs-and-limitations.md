# AROS bugs and limitations found by this project

Problems in AROS itself (not in this repository) that affect
`markdown.datatype`, and how we deal with each one. Nothing here was reported
or sent to the AROS project by us.

Line numbers are from commit `ac8f8469ba`. On 2026-12-19 the files cited were
identical in AROS `master` (`4bdb4827f9`), except where noted. "Seen" means it
happened in our hosted x86-64 tests; "read" means it was found in the source
and not reproduced.

## Bugs

### PrintDTObjectA() crashes (seen)

`workbench/libs/datatypes/printdtobjecta.c:208` calls
`setattrs(DataTypesBase, object, DTA_PrinterProc, ...)`. The macro in
`dt_inlines.h` takes the object first (line 99 of the same file is right), so
the library base is used as an object and the caller crashes in `SetAttrsA()`.
This is independent of the datatype. Probable fix: drop the first argument.

- **How we deal with it:** nothing is needed in the class. MultiView prints
  with `DTM_PRINT` directly and does not hit it. Our print test also sends
  `DTM_PRINT`, from a process of its own (`tests/aros/dtview.c`).

### Copy, write and print read the line list without a lock (read)

`CopyText()`, `CopyTextNowDOS()` and `PrintText()` in
`workbench/classes/datatypes/text/textclass.c` walk the line list without
`si_Lock`. A subclass that rebuilds the list on the layout process can free
lines that a copy or a print is still reading.

- **How we deal with it:** the class swaps a complete new list in under
  `Forbid()` and keeps replaced lines until the running `DTM_COPY`,
  `DTM_WRITE` and `DTM_PRINT` calls end (`native/markdownclass.c`). Holding
  `si_Lock` instead would stop the application at its next layout until the
  printer finished. Tested by resizing during a slow print.

### The error code of a class that refuses a file is lost (seen)

`NewDTObjectA()` (`newdtobjecta.c:358`) ends with `SetIoErr(error)`, and
`error` is still 0 when the class itself returned no object. The application
sees a failure with `IoErr()` 0, without a reason.

- **How we deal with it:** the class sets the right code
  (`DTERROR_INVALID_DATA`, `ERROR_NO_FREE_STORE`, `ERROR_OBJECT_TOO_LARGE`)
  for when this is fixed. Tests check that no object is returned, not the code.

### ObtainDataTypeA() and an empty type list (seen)

Listing types with `DTST_RAM` and a NULL handle uses `GetHead()` of the list
without checking for NULL (`obtaindatatypea.c:196`), so an empty list leads to
an invalid pointer. Reported in the review of AROS pull request
[2770](https://github.com/aros-development-team/AROS/pull/2770) (open on
2026-12-19), which asks for a separate fix in datatypes.library.

- **How we deal with it:** not affected. The class does not list types, and
  our `tests/aros/dtprobe.c` only asks about files. It is unrelated to the
  `dtprobe` tool proposed in that pull request, despite the same name.

### FreeType memory is not safe for several processes (read)

`freetype2.library` creates its memory pool without `MEMF_SEM_PROTECTED`
(`workbench/libs/freetype2/freetype-2.15.0-aros.diff:327`), so two processes
using one FreeType library at the same time can corrupt it. DataTypes measure
text on the layout process and draw on others, so outline fonts are exposed.
AROS pull request
[2811](https://github.com/aros-development-team/AROS/pull/2811) fixes it; on
2026-12-19 it was open, without review, and not in our reference image.

- **How we deal with it:** partly. The class measures while holding
  `si_Lock`, and the superclass does not draw that object without the lock,
  so one object does not race with itself. Other objects and programs still
  can; only the fix in AROS solves that. The default font is a bitmap font.

### FreeType crashes when memory runs out (seen)

`ft_alloc()` in the AROS `ftsystem.c`
(`workbench/libs/freetype2/freetype-2.15.0-aros.diff:90`) writes the block
size through the result of `AllocPooled()` without checking it for NULL. It
also returns an address 4 bytes after that result, so FreeType's structures
are only 4-byte aligned on 64-bit systems, and it cuts the size to 32 bits.
All three were shown with a test and are still in `master`; pull request 2811
changes only the pool flags. A correction waits in a
[local branch](upstream-contributions.md#evidence-and-state-of-the-first-items), with those of the three
problems of datatypes.library above.

- **How we deal with it:** not yet. Our allocation failure test does not cover
  memory taken by FreeType on AROS, because it comes from this pool. The
  proper fix is in AROS. FreeType also lets a program supply its own memory
  functions (`FT_New_Library()`), which is an option to decide on before the
  Cairo renderer goes into the class.

### Outline fonts lose the bottom of some letters (seen, cause unknown)

With `Vera Sans` at size 18 in MultiView, the lower part of letters such as
g, p and j is cut. A plain text file in `ascii.datatype` shows the same cut,
so it does not come from our class.

- **How we deal with it:** nothing is done in the class, which uses the height
  the font reports. The default bitmap font is not affected.

### Standard output lost after showing an outline font (seen)

After `dtview` (our test program) shows a document in `Vera Sans.font`, later
C programs run from the same shell write nothing to standard output, although
`printf()` and the exit code report success. It also happens with a plain
text file and `ascii.datatype`, without our class installed. It does not
happen with the default font, after only opening and closing the font, or
after MultiView (a separate process) shows the same font.

The cause is diagnosed in AROS issue
[2100](https://github.com/aros-development-team/AROS/issues/2100) (comment of
2026-12-07, confirmed there on x86-64 and Raspberry Pi): `freetype2.library`
has one base and opens `posixc.library` for it, in the task of the program that
loads it, and keeps it. Later commands of the same Shell share that task and
get the streams of the ended program. It can also corrupt memory. It matches
all we saw; we did not trace our own case. The same cause is behind
ISSUE-0029 of `aros-inference` and AROS issue
[1699](https://github.com/aros-development-team/AROS/issues/1699).

- **How we deal with it:** `tests/aros/run.sh` uses outline fonts only after
  the steps whose standard output is checked, and the checks fail when an
  output is missing.

### A shared module that links posixc.library breaks other programs (seen)

`posixc.library`, `png.library` and `z.library` have one base per task
(`options pertaskbase`). A class is loaded by one process and expunged on
another. Linked with `-lposixc`, our class opened the base of the first and
closed it on the second, whose own C library then crashed: seen twice in
`____vcformat_StdCBase_relwrapper` and once in `__init_fd`, in a program that
only used the class. It needs a module that outlives the process that loaded
it; loading and expunging it in one process never failed. The cause follows
from the source (`tools/genmodule/writestart.c`, `OpenLib` and `CloseLib`; the
comment on `norootrellibs` there describes this hazard) and is not yet proved
by a minimal program. Related: `~/aros-sdk/notes/2026-12-13-pertaskbase-reuse-across-commands.md`,
and perhaps the lost standard output above.

- **How we deal with it:** the class does not link them. `native/libc.c`
  satisfies the references and two checks keep them out. Since then a class
  loaded by one program and expunged by another leaves the C library of that
  program whole (`dtview expunge` in `tests/aros/rich.sh`).
- **To fix at the origin:** the comparison with `inference.library`, the reason
  for each dropped dependency and the candidates for AROS are in
  [c-runtime-in-modules.md](c-runtime-in-modules.md).

### Atomic operations of m68k never end (seen)

GCC has no atomic instruction it may use for a plain 68000 and calls
`__sync_fetch_and_add_4()`, `__sync_bool_compare_and_swap_4()` and others. AROS
adds them to libgcc with `aros-atomic.c`, part of its patches of GCC. The loop
in `__aros_atomic_cmpxchg()` ends when the value that `CAS` gives back equals the
*new* one. `CAS` gives back the *old* one when it succeeds, so the loop goes on,
and an addition is made again and again.

Seen on the emulated A3000 with GCC 6.5: Cairo stops for ever at
`cairo_ft_font_face_create_for_ft_face()`. `cairo` and `bidi` showed an empty
window. The functions also use `CAS`, which a 68000 does not have.

Our correction for AROS is [pull request 2901](https://github.com/aros-development-team/AROS/pull/2901).
Its test has 218 checks: with the present functions it stops at the first one;
with the corrected libgcc of GCC 6.5.0 and 10.5.0 all pass on an emulated 68000
and 68030.

- **How we deal with it:** `native/atomics.c` defines the ones the graphics
  libraries call, with `Forbid()`, before libgcc is looked at. It also has the
  `__atomic_*_4()` that HarfBuzz calls and that no library of the SDK defines.
- **To fix at the origin:** T5 in
  [upstream-contributions.md](upstream-contributions.md#t-development-tools).

### Forbid() does not protect shared data with several processors (read)

In SMP builds `Forbid()` holds only the processor that calls it
(`rom/exec/forbid.c`). A process that runs code of a module therefore cannot
say safely "I am gone" before the module is expunged.

- **How we deal with it:** counters are atomic or changed under `si_Lock`. The
  end of the clipboard process (`native/clip.c`) still relies on `Forbid()`:
  right with one processor, open with several. Nothing was tested on SMP.

### DisplayBeep() in a gadget's method can stop two programs (seen)

`DoGadgetMethodA()` and the input handler call a gadget with Intuition's
`GadgetLock` held. `DisplayBeep()` then takes `WindowLock` and, in
`RenderScreenBar()`, the locks of the layers before `GadgetLock`. Meanwhile
`SetWindowTitles()` of another task holds the layers and waits for `GadgetLock`.
MultiView stopped like this after a refused link, once in eight runs. Nothing in
the Autodoc of `DisplayBeep()` warns of it.

- **How we deal with it:** the class beeps from a process of its own. 24 runs
  afterwards without a stop.

## Limitations

### No text search (read)

The search code of `text.datatype` is excluded on AROS (`#ifndef __AROS__`,
`textclass.c:3097`) and `text.conf` has no `DTM_TRIGGER`, but the class still
lists search among its trigger methods. MultiView therefore offers search
commands that do nothing, for Markdown as for other text types.

- **How we deal with it:** the class has its [own search](native-class.md#search)
  (U7). Other text types are as before.

### Empty files have no type (seen)

`ExamineLock()` (`helpfuncs.c:259`) needs at least one byte, so a 0-byte file
is never identified, whatever its name.

- **How we deal with it:** nothing can be done in the class, which is never
  called. The class itself accepts empty text. The test records the refusal.

### Text from the clipboard is never Markdown (seen)

The type of clipboard data comes from its contents, with an empty file name.
Text is an IFF `FTXT` and opens as plain text.

- **How we deal with it:** accepted. Our descriptor needs the `.md` or
  `.markdown` name; plain text has no safe mark that identifies Markdown.

### One font, fixed rows, 8-bit text, 16-bit positions (read)

`text.datatype` draws the whole object with one font and one row height, from
8-bit strings, and `struct Line` has 16-bit `ln_XOffset` and `ln_Width`.

- **How we deal with it:** headings differ by bold and underline; text is
  converted to ISO-8859-1 with short equivalents or `?`; runs past 65535
  pixels are dropped (`src/amdt_textrows.c`). The planned renderer of our own
  removes these limits.

### text.datatype copies and saves only ISO-8859-1 (seen)

The superclass copies what it displays: `CopyTextNowIFF()` and
`CopyTextNowDOS()` (`textclass.c`) write the bytes of `struct Line`, in one
`CHRS` chunk. Two things are lost:

- **Characters.** `struct Line` is drawn with `Text()`, one byte for each
  character, so a subclass must convert before it makes the lines. Nothing in
  the class or in the chunk tells which character set the bytes have.
- **The text itself.** The lines are those of the display: a paragraph is
  broken where the window broke it, with the marks and indents of the display.

The selection is private to the superclass (`struct Text_Data`, no attribute
or method reads it). It is copied by a process of the superclass when the
button goes up, and then forgotten. So a subclass cannot copy those marked
characters from a better source; it has to keep a selection of its own.

Every class built on `text.datatype` is affected. It is a design of 8-bit
systems, not a programming error, but today it loses data.

- **How we deal with it:** copying and IFF saving of the whole document no
  longer reach the superclass: the text is extracted from the document and
  written with both `CHRS` and `UTF8`
  ([format](native-class.md#clipboard-and-iff)). In the rich view the
  selection is ours too. **Still affected:** the mouse selection when the
  document is shown as text (any profile without memory, or the rich ones without a
  view). Printing too.
- **At the origin:** [X1](upstream-contributions.md#marked-text-from-the-subclass-x1),
  in a local branch: the superclass asks the subclass for the text. Our class
  already answers, so the mouse selection is right wherever that version is
  installed. With the one of today it stays as described. No selection of our own
  for `native`.

### The static C library has no malloc() (seen)

`libstdc.static.a` has no allocation functions, and those of the shared
library depend on the C context of the opener, while a class allocates on one
process and frees on another.

- **How we deal with it:** `native/memory.c` implements them with
  `AllocVec()`, whose memory belongs to no process.

### The layout process has a small stack (read; use measured)

datatypes.library starts the layout process with `AROS_STACKSIZE`
(`doasynclayout.c:191`): 40960 bytes on x86-64 and 16384 on m68k. Laying out
and drawing `tests/fixtures/render.md` with Cairo used up to 30368 bytes of
stack on x86-64.

- **How we deal with it:** every use of the graphics libraries runs on a stack
  of 128 KB allocated for that call (`native/view.c`). The most used in the
  class was 28992 bytes. m68k was not measured.

### WritePixelArrayAlpha() does not take Cairo's transparent pixels (seen)

Cairo stores colours already multiplied by their alpha;
`WritePixelArrayAlpha()` multiplies them again. 50% red on white gives
`bf7f7f` instead of `ff7f7f`. This is a difference of convention, not a bug.

- **How we deal with it:** the renderer gives an opaque picture and
  `WritePixelArray()` copies it. Transparency is resolved inside Cairo.

# Workarounds and when they go

What to contribute, with versions, priority and order:
[upstream-contributions.md](upstream-contributions.md).

By the [engineering guidelines](engineering-guidelines.md) each item is to be
fixed at its origin, apart from this repository. Details are in the sections of
this document.

| Deficiency | Origin to fix | Workaround meanwhile | Goes when |
|---|---|---|---|
| Cairo without mutexes | contrib Cairo recipe, C1a | one semaphore around the renderer | C1a, C1b and C1c pass |
| Pixman without per-task data | contrib Pixman recipe, C1b | the same semaphore | the same |
| FreeType NULL dereference, alignment | AROS `ftsystem.c` | none in place | no workaround wanted; blocks production qualification |
| FreeType pool not safe for several processes | AROS, pull request 2811 | none for other programs | that fix is in the image used |
| HarfBuzz hides a lack of memory | HarfBuzz tables loaded lazily | drop the result when an allocation was refused | a build of HarfBuzz reports the failure |
| Stack use of layout and drawing | not identified yet: measure by library first | own stack for the renderer | the cause is fixed, or shown to be legitimate use |
| `PrintDTObjectA()` crash | AROS datatypes.library | see its section | the fix is in the image used |
| `posixc.library` in a shared module | genmodule, or the C libraries | `native/libc.c`, link check | a module can use a C library safely |
| Static tables kept after expunge | contrib recipes, libstdc++ | build options, `native/libc.c` | the recipes free them |
| MD4C 0.6.0 turns the tabs before code into spaces | MD4C, its commit `2671f25`, after 0.6.0 | that commit as a patch, `tools/md4c-0.6.0-tabs.diff`; our own recovery is gone | a release of MD4C has it |
| `text.datatype` copies only ISO-8859-1 | `text.datatype`, X1, in a local branch | own extraction and own FTXT (`native/clip.c`); `TDTM_GETMARKED` answered for a superclass that asks | not to be removed: it is also what gives the text without the line breaks of the window |
| Atomic operations of m68k | the GCC patches of AROS, T5 | `native/atomics.c` | the central m68k pair has a corrected libgcc; the `__atomic_*_4()` stay ours |
| End of a process in a module, SMP | exec, or a protocol for modules | `Forbid()`, one processor only | AROS offers a safe way |
| Standard output lost | freetype2.library and posixc.library, issue 2100 | order of the test steps | that issue is fixed in the image used |

The semaphore protects only this class. Other programs using the same
libraries need the fix itself, which is why it is not the solution.

# Graphics libraries (Pixman, Cairo, HarfBuzz)

These come from the AROS `contrib` recipes or from the libraries themselves.

### Cairo has no mutexes and Pixman no per-task data (read)

The `contrib` recipes build Cairo with `CAIRO_NO_MUTEX` and Pixman with
`PIXMAN_NO_TLS`, so two processes must not use them at the same time.

- **How we deal with it:** one semaphore around every renderer call. Tested
  with 8 processes. Without the semaphore the same test also gave the right
  pictures, which proves nothing: it is one run on a single-CPU system.

### Cairo keeps released fonts (seen, on every system)

Cairo keeps the last 256 released scaled fonts, each with its font file.
Loading and releasing our 7 fonts for every object kept about 4.2 MB each time
and levelled off at 183 MB on the host. The test system has 256 MB.

- **How we deal with it:** the class loads its fonts once, shares them among
  its objects, and calls `cairo_debug_reset_static_data()` when it is expunged.

### HarfBuzz 14.5.0 refuses very long runs (seen, on every system)

A run of 524,289 to 1,048,575 characters fails as if memory were short, because
a limit overflows. Corrected in 15.2.0.

- **How we deal with it:** nothing special. The document is shown as rows of
  text, as for any failure of the rich view. Goes when the recipe has 15.2.0.

### HarfBuzz hides a lack of memory (seen, on every system)

When HarfBuzz cannot allocate memory for a font table it goes on as if the
table were empty: default metrics, no ligatures, no kerning. It reports no
error, and the font may stay that way. Of the injected allocation failures, 22
gave a wrong picture without an error (684 injected on the host, 543 on AROS).

- **How we deal with it:** `native/memory.c` counts refused allocations. If the
  count moves during an operation, `native/view.c` drops the result and the
  fonts, whatever the libraries reported, and the document is shown as text
  until the next layout. 166 refusals gave 166 times text, no wrong picture.

### Static tables are not freed when a module leaves (seen)

Each load and expunge of the class lost about 85 KB, in 10 blocks: 72704 bytes
of the libstdc++ emergency pool for exceptions, 5 Pixman implementations of
2064 bytes, and HarfBuzz's function tables and languages. A program does not
notice; a module that comes and goes does.

- **libstdc++:** linked only for `std::__throw_system_error()`, which
  HarfBuzz's `std::mutex` refers to. `native/libc.c` defines it. Origin: a
  HarfBuzz build without `std::mutex`, or the pool in the AROS libstdc++.
- **Pixman:** has a destructor, off in the configuration used. The port now
  sets `TOOLCHAIN_SUPPORTS_ATTRIBUTE_DESTRUCTOR`. Origin: the contrib recipe.
- **HarfBuzz:** frees its tables only with `HB_USE_ATEXIT`, which the port now
  sets. Origin: the contrib recipe.

With all three the class leaves no block and no byte behind after 6 cycles
(`dtview flush` in `tests/aros/rich.sh`).

### Building notes

- Cairo must be built with `b_staticpic=false`, as `config/conf.meson.in` does:
  the AROS loader has no GOT relocations and refuses the program. The shell
  then leaves `RC` as it was, so a script can take that for success.
- On an overlay file system the guest can hang when opening a large file:
  `emul-handler` opens read-write, the host first copies the whole file, and
  the timer signals of AROS interrupt the copy for ever. Seen with a 19 MB
  font. Our port tests put such files in the writable layer.
