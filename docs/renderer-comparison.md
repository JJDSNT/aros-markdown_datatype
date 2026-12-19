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

# After the convergence work

Measured 2026-12-19, same host and method, after the changes described in
[bidi-compositor.md](bidi-compositor.md). Nothing else ran during the
measurements. The bidi compositor only; the others did not change.

| Document | Layout before | Layout now | Memory before | Memory now | View before | View now |
|---|---:|---:|---:|---:|---:|---:|
| `render.md`, 1 KB | 0.9 ms | 0.6 ms | 233 KB | 86 KB | 0.4 ms | 0.3 ms |
| research 0001, 28 KB | 22.9 ms | 13.2 ms | 4055 KB | 236 KB | 0.8 ms | 1.2 ms |
| the same fifteen times, 420 KB | 352.4 ms | 188.4 ms | 61523 KB | 523 KB | 9.3 ms | 1.2 ms |

Memory is that of the retained page after one view. The original compositor
needs 85.4 ms and 5534 KB for the last document.

Page heights at 620 pixels, original / bidi: `render.md` 1324 / 1334, research
0001 8989 / 8790. The long document is shorter because its table columns
differ a little.

## Host and hosted AROS

[page_costs.c](../research/probes/page_costs.c) on the 420 KB document. The
clock of the AROS guest moves in steps of 5 ms, so only means and large figures
count there.

| | Linux | Hosted AROS |
|---|---:|---:|
| Scrolling 18 pixels at a time, mean per view | 0.5 ms | 0.7 ms |
| Scrolling a page at a time, mean per view | 1.2 ms | 1.6 ms |
| Jumping through the document, mean per view | 1.9 ms | 2.7 ms |
| Resize 620 to 640, reusing measures / from nothing | 175 / 216 ms | 245 / 320 ms |
| Resize 400 to 300, reusing measures / from nothing | 202 / 238 ms | 340 / 420 ms |

- The cost was not moved to scrolling: the slowest of 3000 views took 4 ms on
  the host. The cache at its minimum scrolls as fast, so its size matters for
  memory, not for speed.
- On resize 22 to 33% of the blocks keep their measures. The rest wraps, and
  its lines do change. That saves 15 to 20% on the host and 20 to 30% on AROS.

Layout time against size, in ms:

| Content | 25 KB | 50 KB | 100 KB | 200 KB | 400 KB | 800 KB | AROS, 800 KB |
|---|---:|---:|---:|---:|---:|---:|---:|
| one paragraph | 10 | 21 | 45 | 97 | 205 | 409 | 510 |
| list items | 7 | 15 | 29 | 66 | 127 | 252 | 650 |
| table rows | 13 | 24 | 49 | 96 | 200 | 401 | 1530 |
| code lines | 5 | 12 | 24 | 48 | 94 | 183 | 360 |

Growth is linear on both systems. Twelve further kinds of content (styles,
links, Hebrew, Arabic, CJK, entities, nested lists, small tables, emoji) are
linear up to 200 KB on the host.

Open: documents of many small blocks cost 2.6 to 3.8 times more on AROS than on
the host, running text only 1.2 times. The number of allocations per block is
the suspect, not yet measured; the class has its own allocator, so this is to
be measured there.
