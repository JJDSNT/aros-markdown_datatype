# Comparison of the composition paths

Date: 2026-12-19, measured at commit `de758cc`, before the convergence work.
This is the evidence behind the [architecture decision](architecture.md) and a
reference for when the original compositor is retired. It is a record, not a
benchmark: one x86-64 host, best of seven runs, no m68k figures.

| | Text | Cairo original | Cairo bidi |
|---|---|---|---|
| Code | `amdt_textrows.c`, `native/` | `amdt_cairo.c` | `amdt_cairo_bidi_page.c`, `amdt_bidi_*` |
| Drawn by | `text.datatype`, graphics.library fonts | Cairo, Pixman, HarfBuzz, FreeType | same, plus SheenBidi and libunibreak |
| Layout engine | `amdt_layout.c` | `amdt_layout.c` | its own; `amdt_layout.c` for code and HTML blocks |
| In the class | yes | no | no |

All three share the parser and the document model.

## Cost

Width 620 pixels, view of 620x480. Memory is what the layout keeps while the
document is open, without the model, the fonts or the picture. Program:
[renderer_costs.c](../research/probes/renderer_costs.c).

| Document | Path | Layout | Memory | One view |
|---|---|---:|---:|---:|
| `render.md`, 1 KB (model 28 KB) | text | 0.1 ms | 8 KB | not measured |
| | original | 0.3 ms | 31 KB | 0.7 ms |
| | bidi | 0.9 ms | 233 KB | 0.4 ms |
| research 0001, 28 KB (model 104 KB) | text | 1.6 ms | 56 KB | not measured |
| | original | 5.5 ms | 444 KB | 6.8 ms |
| | bidi | 22.9 ms | 4055 KB | 0.8 ms |
| research 0001 fifteen times, 420 KB (model 1636 KB) | text | 27.9 ms | 896 KB | not measured |
| | original | 86.6 ms | 5534 KB | 94.9 ms |
| | bidi | 352.4 ms | 61523 KB | 9.3 ms |

- The bidi compositor costs about 4 times the layout time and 11 times the
  memory of the original: it keeps the glyphs, clusters and caret stops of the
  whole document. That is the main thing to correct, for m68k above all.
- The original was drawn without its ink index, which its viewer prepares and
  which makes later views cheaper; the view column is its worst case.
- The text figures exclude drawing, which the system does.
- An earlier single measurement had suggested only 50% more layout time (17
  against 25 ms on research 0001, first run of each). The table replaces it.

## What each one accepts

| | Text | Cairo original | Cairo bidi |
|---|---|---|---|
| CommonMark 0.31.2, 652 examples | not run | 1 refused | 1 refused, the same |
| GFM 0.29, 672 examples | not run | 1 refused | 1 refused, the same |
| GFM extensions, 30 examples | not run | 3 refused | 3 refused, the same |
| Arabic, Hebrew | `?` | whole document refused | shown |
| Character no font has, in prose | `?` | whole document refused | whole document refused |
| The same in a code block | `?` | whole document refused | visible label |
| Many short blocks (`native.md` repeated) | not run | 335 KB shown | refused above 58 KB (2048 blocks) |
| Running text (research 0001 repeated) | not run | not run | refused above 475 KB (2048 blocks, with 65536 fitting attempts close behind) |

The original has ceilings too, only higher: 100000 lines and 100000 fragments.

## Appearance and interaction

| | Text | Cairo original | Cairo bidi |
|---|---|---|---|
| Heading sizes, cell boxes, code colours | no | yes | yes |
| Height of `render.md` / research 0001 at 620 pixels | not measured | 1324 / 8971 | 1521 / 11247 |
| Space between lines / between blocks | font height / none | 0 / 7 pixels | 4 / 10 pixels |
| Selection and copy | mouse | mouse | mouse and keyboard |
| Cancel during layout | yes | no | yes |
| Printing | yes | no | no |

Of the 11 reference pictures, 4 come from the original (`page-*`) and 7 from
the bidi code (`bidi-*`).
