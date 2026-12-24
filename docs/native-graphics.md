# The native profile, drawn by itself

Date: 2026-12-24. State: **approved by the owner on 2026-12-24**, under the
[conditions](#conditions-of-the-owner) below. The decision it answers is in
[native-next.md](native-next.md#decided-by-the-owner-on-2026-12-24).

## Goal

`native` becomes a good-looking view for classic Amigas: drawn with
`graphics.library` and the fonts of the system, without Cairo, Pixman, HarfBuzz
or FreeType linked in. The text of `text.datatype` stays as the contingency.

- Looks: comparable to `md4a.datatype` or better. It is a reference to compare
  with, never a source.
- Speed: at least that of `md4a.datatype` on the reference machine (A3000,
  68030, 16-bit screen).
- Memory: what `native` uses now is the measure.
- Nothing is lost: selection, copying (`CHRS` and `UTF8`), links, going back,
  keyboard, printing, saving.

## What is there already

| Part | State |
|---|---|
| Layout in pixels: heading levels, indents, cells with widths and alignment, code header, gaps | `amdt_layout.c`, measured through a callback; knows no graphics library |
| Selection and copying | `amdt_selection.c`, positions in the document, no graphics library |
| Links, anchors, copying code | `amdt_action.c`, the same |
| Pointer, drag, focus, going back, scrolling | `amdt_viewer.c`; until step 1 written against the pages of Cairo |
| Meeting point with the class | `native/view.h`: six functions. The class does not know what draws |

So the missing part is one file that draws and measures, and a controller that
does not need Cairo.

## Architecture

```text
markdownclass.c
   |- view.h: ViewLayout, ViewDraw, ViewHandle, ViewSelection, ViewGetRange, ViewFree
   |     |- view.c      cairo, bidi: Cairo                    (as now)
   |     `- gfxview.c   native: graphics.library, diskfont    (new)
   |            |- amdt_layout.c, amdt_selection.c, amdt_action.c   (as now)
   |            `- controller of amdt_viewer.c, over a table of page functions
   `- text rows and text.datatype: contingency and printing   (as now)
```

1. **One controller.** `amdt_viewer.c` asks its page few things: size, position
   at a point, action at a point, place of an anchor or a node. These go into a
   small table of functions; Cairo's page and the new one each fill it. No
   second copy of drag, focus or history.
2. **Fonts.** Regular, bold, italic and fixed faces and two or three heading
   sizes, chosen among what `AvailFonts()` lists, starting from the font the
   user set. Without a larger size a heading is bold with more space around it;
   bitmap fonts are not scaled up. Widths come from the font once, 256 for each
   face, so measuring calls no library.
3. **Colours** from the pens of the screen, with `ObtainBestPen()` for the
   backgrounds, so it also works with 4 to 256 colours, where the rich
   profiles cannot. On two colours: lines and no backgrounds.
4. **Characters.** As now: ISO-8859-1, else an equivalent or `?`. Copying gives
   the original.
5. **Contingency.** No fonts, no memory or a failure: text rows, by the same way
   back that the rich profiles use.

## What the measurements ask for

The figures are in [renderer-comparison.md](renderer-comparison.md#on-m68k).

| Seen on the A3000 | Consequence |
|---|---|
| A call of `Text()` costs about 1.5 ms before the first letter | one call for each stretch of equal style, never one for each word: `merge` of the layout |
| Bold made by the system costs 5 times the plain text | a real bold face; without one, the plain text twice, one pixel apart |
| `ScrollRaster()` of a window costs 2.3 ms | scrolling moves what is there and draws only the strip that appears |
| `FreeVec()` costs up to a millisecond when memory is in pieces | few large blocks: a layout for each block of the document, made when it comes into view, as the text rows and the rich view do |

## Steps

Each ends with all tests of the three profiles passing and is a commit of its
own. Until step 4 is accepted `native` goes on showing text, so nothing has to
be taken back.

| Step | Contents | Accepted when |
|---|---|---|
| 1, **done** | The controller over a table of page functions: `amdt_controller.h`, `amdt_page.h`; Cairo's pages in `amdt_viewer_cairo.c` | the same pictures and the same results of every test of `cairo` and `bidi`, on both systems; no slower |
| 2 | `gfxview.c`: fonts, widths, paragraphs, headings, lists, quotes, links; drawing and scrolling | pictures looked at beside `md4a` on x86-64 and m68k; positions tested on the host with a font of known widths |
| 3 | Tables with borders, alignment and columns by contents; code on a background with its copy sign; spacing | no word cut while the table has room; the same tables as `md4a` side by side |
| 4 | Selection, copying, keyboard, going back; the contingency; becomes what `native` shows | the checks `run.sh` and `rich.sh` make of these, for `native`; refused memory and leaks |
| 5 | Measured on the A3000 with `dtview cost` against `md4a` and `ascii.datatype`; screens of 4, 16 and 256 colours | the goals above, or the difference explained to the owner |

Not in this scope: pictures (U6), footnotes (U14), colours in code, scripts
outside ISO-8859-1.

## Conditions of the owner

They hold for every step, not only for the one that touches them:

1. The common controller causes no regression in the rich profiles.
2. The native renderer brings in no external graphics library. The link check
   of the build proves it: only libraries of the system are opened.
3. The text contingency stays available, and is tested.
4. Looks and speed of `md4a.datatype` are references of acceptance.
5. The memory and the scrolling `native` has now are kept, and its layout
   becomes cheaper: 1.5 times the time of `md4a.datatype` with small documents
   and 8 times with 100 KB.

## Step 1, checked on 2026-12-24

- Host: the tests of the controller and of both pages pass without a change in
  them, also with the sanitizers; their four pictures are the same byte for byte.
- Hosted AROS x86-64: `rich.sh` 57 of 57 (`bidi`) and 56 of 56 (`cairo`), every
  picture equal to the host's; `run.sh` 101 of 101 in the three profiles.
- Speed on AROS x86-64, scroll 0.95 and 0.80 ms: as before.
- Not run: the new controller on m68k. The figures of the rich profiles there are
  of the version before it.

## Risks

- **Selection is ours.** Now `text.datatype` does it for `native`. The engine
  exists and is tested in the rich profiles, but not with system fonts.
- **Fonts differ between machines.** A plain Amiga may have `topaz` alone. The
  view must be good with it, not only with outline fonts.
- **Times of the emulator are optimistic**, so the comparison with `md4a` in the
  same guest decides, not the figure alone.

## Two defects of the text that stay to be corrected

They are of the contingency as well and need no new architecture: a word cut in
a narrow column while another has room ("Alinhamen / to"), and no space between
rows with a small font.
