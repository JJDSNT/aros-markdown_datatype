# The native profile, drawn by itself

Date: 2026-12-24. State: **done; results accepted and U19
closed by the owner on 2026-12-24**, under the [conditions](#conditions-of-the-owner)
below. What is left to qualify on m68k is in the
[roadmap](native-next.md#functional-work) and holds nothing up. The decision it answers is in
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

## What it looks like

An emulated A3000, 800x600 in 16 bits, `tests/fixtures/render.md`, the same window
and the same place of the document. `native` draws the text in the font the user
set, here `topaz` 8 and then `arial` 13; `md4a.datatype` (`34f1049a15`) chose a
proportional font by itself.

![native with topaz, native with arial, md4a.datatype](images/native-md4a-a3000.png)

With 4 and 16 colours, 640x400, and part of the document selected:

![native with 4 and with 16 colours](images/native-few-colours.png)

Hosted AROS x86-64, `arial` 13:

![native on x86-64](images/native-x86_64.png)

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
| 2, **done** | `amdt_plain.c`, `gfxview.c`: fonts, widths, paragraphs, headings, lists, quotes, links; drawing and scrolling | pictures looked at beside `md4a` on x86-64 and m68k; positions tested on the host with a font of known widths |
| 3, **done** | Tables with borders, alignment and columns by contents; code on a background with its copy sign; spacing | no word cut while the table has room; the same tables as `md4a` side by side |
| 4, **done** | Selection, copying, keyboard, going back; the contingency; becomes what `native` shows | the checks `run.sh` and `rich.sh` make of these, for `native`; refused memory and leaks |
| 5, **done** | Measured on the A3000 with `dtview cost` against `md4a` and `ascii.datatype`; screens of 4, 16 and 256 colours | the goals above, or the difference explained to the owner |

Not in this scope: pictures (U6, done later), footnotes (U14, done later), colours in code, scripts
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

## Steps 2 to 4: how it is built

Two parts, so that what decides can be tested without AROS:

- `src/amdt_plain.c`, portable: the page behind the controller. It measures with
  256 widths for each face, keeps the height of every block and the layouts of
  the last ones used, and draws by two functions, a rectangle and a text.
- `native/gfxview.c`: fonts, pens, clipping, moving the window. It opens
  `diskfont.library` and nothing else beyond what the class had.

It is what `native` shows since 2026-12-24. `MarkdownFonts=none` turns it off, as
in the other profiles, and shows the text; that is how `run.sh` tests it.

**Fonts.** The text has the font the user set. Bold and italic faces of that size
are taken if they exist; else bold is drawn twice, one pixel apart, and italic is
made by the system. Headings are about 2, 1.5 and 1.25 times the text, only from
sizes that were drawn as such: of the user's family, else of `helvetica`, `arial`
or `times`, else the bold text. Code is in a fixed font.

**What made it cheap**

| Found | Done |
|---|---|
| The layout asked for the width of one letter at a time | whole words (`span`), divided only when they do not fit |
| It asked the system for memory for every cell of a table, at up to 1 ms a call | blocks are used again (`amdt_pool.c`). The text of 100 KB: 28.9 s to 9.3 s |
| Every cell was laid out twice, to measure and to wrap | once, if it fits its column |
| A new width laid out all blocks | not those in which nothing had to give way to the width |
| Scrolling drew the window | it moves it and draws the strip that appears |
| Selecting drew the window | only the rows whose look changed |

The first three also serve the text of `text.datatype`. The columns of its tables
no longer cut a word while another has room.

**Stack.** `GM_RENDER` can come on the small stack of `input.device`, so the view
brings its own, 48 KB. 118 quotes one inside the other needed 70 KB of it; now a
level costs 112 bytes in place of 576 and the worst document the parser accepts
needs less than 20 KB on x86-64.

**Tests.** `tests/test_plain.c`, on the host: any part drawn equals the same part
of the whole; a page that went through other widths equals a fresh one; a
selection changes only the rows it says; the keys reach every place forth and
back. `tests/aros/drawn.sh`, in the guest (`TARGET=m68k` for a 68030): what scrolling and selecting leave on
the window equals a new drawing, also with a part hidden; refused memory; leaks;
MultiView by its keys.

**Checked on 2026-12-24**

- Hosted AROS x86-64: `drawn.sh` 29 of 29. No regression of the others: `run.sh`
  101 of 101 in the three profiles, `rich.sh` 57 of 57 (`bidi`) and 56 of 56
  (`cairo`), one step of scrolling 0.85 ms, 44 documents with the same pictures as
  on the host.
- m68k, emulated 68030 without a graphics card, on the Workbench screen: 28 of 29
  in one run. The one that failed, four windows at once, was a defect of the test:
  it also read the part of a window that hangs over the edge of the screen. With
  the test corrected that part gives 40 pictures of 40, twice, where the old one
  gave 20 and 23.
- Screens of 4, 16 and 256 colours on the A3000: scrolling and selecting give what
  a new drawing gives. With 4 colours the background of code and of table heads
  is lost, and the borders stay.
- Figures against `md4a.datatype`: [on m68k](renderer-comparison.md#on-m68k). The
  goals of condition 5 are met with the three documents.
- No real machine, and no 68000, 68020 or 68040, has run it.

## Risks

- **Fonts differ between machines.** A plain Amiga may have `topaz` alone. The
  view must be good with it, not only with outline fonts.
- **Times of the emulator are optimistic**, so the comparison with `md4a` in the
  same guest decides, not the figure alone.

## A defect of the text that stays

No space between rows with a small font: `text.datatype` sets the rows at the
height of the font. It is of the contingency alone.
