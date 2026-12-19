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

### ObtainDataTypeA() and an empty type list (read)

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

### Outline fonts lose the bottom of some letters (seen, cause unknown)

With `Vera Sans` at size 18 in MultiView, the lower part of letters such as
g, p and j is cut. A plain text file in `ascii.datatype` shows the same cut,
so it does not come from our class.

- **How we deal with it:** nothing is done in the class, which uses the height
  the font reports. The default bitmap font is not affected.

### Standard output lost after showing an outline font (seen, cause unknown)

After `dtview` (our test program) shows a document in `Vera Sans.font`, later
C programs run from the same shell write nothing to standard output, although
`printf()` and the exit code report success. It also happens with a plain
text file and `ascii.datatype`, without our class installed. It does not
happen with the default font, after only opening and closing the font, or
after MultiView (a separate process) shows the same font. We have not shown
that AROS is at fault rather than `dtview`, nor a link to the FreeType problem
above.

- **How we deal with it:** `tests/aros/run.sh` uses outline fonts only after
  the steps whose standard output is checked, and the checks fail when an
  output is missing.

## Limitations

### No text search (read)

The search code of `text.datatype` is excluded on AROS (`#ifndef __AROS__`,
`textclass.c:3097`) and `text.conf` has no `DTM_TRIGGER`, but the class still
lists search among its trigger methods. MultiView therefore offers search
commands that do nothing, for Markdown as for other text types.

- **How we deal with it:** documented as missing. Search would have to be
  written in our class or enabled in `text.datatype`.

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

### The static C library has no malloc() (seen)

`libstdc.static.a` has no allocation functions, and those of the shared
library depend on the C context of the opener, while a class allocates on one
process and frees on another.

- **How we deal with it:** `native/memory.c` implements them with
  `AllocVec()`, whose memory belongs to no process.
