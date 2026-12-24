# Comparison of the composition paths

Date: 2026-12-19, measured at commit `de758cc`, before the convergence work.
This is the evidence behind the [architecture decision](architecture.md) and a
reference for when the original compositor is retired. It is a record, not a
benchmark: one x86-64 host, best of seven runs. For m68k see [the end](#on-m68k).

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

# Equal conditions

Measured 2026-12-19 on branch `compositor-comparison`. The comparison above was
uneven: only the bidi compositor had been optimized, and much of that work has
nothing to do with bidi. Here the optimizations that fit the other two paths
are applied to them as a prototype, and two more to the bidi one, and all are
measured with one program. The product is unchanged.

[research/compositor-comparison](../research/compositor-comparison):
`transferable.patch` (the prototype, against `src/` and `include/`), `costs.c`,
`profile.c`, `build.sh`, `measure.sh`, `sizes.sh`.

## What transfers

| Optimization | Text | Cairo original | Bidi |
|---|---|---|---|
| Lay out one block at a time, keep only what is shown | applied: rows per block | applied: blocks remade on demand | has it |
| Draw only what can reach the view, by the reach of the fonts | drawn by the system | applied, replaces the ink index | has it |
| Reuse measures on resize | not needed | applied: advances of words, for any width | has it, for blocks that did not wrap |
| Join the units of a line in one fragment | applied: there was one of 52 bytes for each character | not needed, one for each word | not needed |
| Guess the break from known advances, then shape exactly | not applicable | not applicable: words are measured apart | new: applied |
| No bidi algorithm for paragraphs that cannot need it | not applicable | not applicable | new: applied |

Every prototype gives the output of the code it replaces. Text: same rows and
runs in the five documents and 4 more. Original: 114 views of the five
documents with the same pixels as drawing everything without an index. Bidi:
same pictures of every screen of the five documents and 5 more; the existing
renderer tests pass, with the bidi corpora and all 11 reference pictures.

## Documents and conditions

Width 620, view 620x480, same DejaVu fonts. Best of five layouts, each view at
another position. One path and one document per process, nothing else running.
All are left-to-right, and characters no font has were replaced, because the
original refuses the whole document for one of them.

| Name | Content | Size |
|---|---|---:|
| en | documentation of this repository | 340 KB |
| pt | Portuguese project documents | 371 KB |
| table | tables of 4 columns, 40 rows each | 101 KB |
| code | C sources in code blocks | 169 KB |
| small | `README.md` | 16 KB |

The texts are not in the repository; any documents of this kind will do.

## Layout time, ms

"Now" is the code as it is, "+" the prototype. The original "now" includes the
ink index its viewer prepares; without it, see views below.

| | Text now | Text + | Original now | Original + | Bidi now | Bidi + |
|---|---:|---:|---:|---:|---:|---:|
| en, Linux | 21 | 18 | 253 | 32 | 159 | 97 |
| pt, Linux | 30 | 26 | 329 | 44 | 258 | 186 |
| table, Linux | 12 | 10 | 102 | 16 | 86 | 70 |
| code, Linux | 10 | 7 | 48 | 21 | 34 | 34 |
| small, Linux | 0.8 | 0.7 | 11 | 1.7 | 6.2 | 3.9 |
| en, AROS | 29 | 24 | 510 | 45 | 228 | 136 |
| pt, AROS | 41 | 33 | 618 | 64 | 398 | 267 |
| table, AROS | 28 | 25 | 213 | 35 | 207 | 165 |
| code, AROS | 11 | 7 | 66 | 17 | 45 | 45 |
| small, AROS | 1.0 | 1.0 | 20 | 3.0 | 8.5 | 4.5 |

Mean of seven new widths, Linux / AROS, ms:

| | Text + | Original now | Original + | Bidi now | Bidi + |
|---|---:|---:|---:|---:|---:|
| en | 19 / 24 | 264 / 479 | 16 / 20 | 153 / 209 | 93 / 116 |
| pt | 27 / 34 | 329 / 614 | 21 / 27 | 215 / 303 | 145 / 185 |
| table | 11 / 28 | 108 / 212 | 10 / 25 | 21 / 37 | 14 / 22 |
| code | 7 / 7 | 46 / 68 | 10 / 12 | 0 / 0 | 0 / 0 |

## Memory, KB (Linux)

Peak while laying out / kept, without document, fonts and pictures:

| | Text now | Text + | Original now | Original + | Bidi now | Bidi + |
|---|---:|---:|---:|---:|---:|---:|
| en | 40398 / 704 | 1070 / 704 | 8863 / 5713 | 986 / 907 | 1377 / 854 | 1361 / 853 |
| pt | 40398 / 896 | 1567 / 896 | 8683 / 5789 | 1976 / 1425 | 1222 / 825 | 1222 / 826 |
| table | 10416 / 320 | 449 / 320 | 2927 / 2228 | 752 / 621 | 3150 / 2195 | 3148 / 2193 |
| code | 20177 / 352 | 688 / 352 | 660 / 642 | 906 / 906 | 3372 / 2343 | 3373 / 2343 |

Stack (Linux): text up to 11.2 KB, both Cairo paths 32.6 to 33.0 KB. It is
the stack of the libraries, not of the compositor.

## Views, mean ms, Linux / AROS

| | Original without index | Original with index | Original + | Bidi now | Bidi + |
|---|---:|---:|---:|---:|---:|
| en, by 18 pixels | 107 / 206 | 1.1 / 1.7 | 1.2 / 2.0 | 0.5 / 0.7 | 0.5 / 0.7 |
| en, by pages | 110 / 200 | 1.1 / 1.7 | 1.4 / 2.1 | 1.2 / 1.6 | 0.9 / 1.1 |
| pt, by pages | 122 / 228 | 1.2 / 1.8 | 1.5 / 2.3 | 1.4 / 1.6 | 1.0 / 1.3 |
| table, by pages | 36 / 63 | 1.0 / 1.4 | 1.1 / 1.7 | 1.0 / 1.5 | 0.8 / 1.2 |
| code, far jumps | 25 / 22 | 0.6 / 0.7 | 0.6 / 1.0 | 2.9 / 4.0 | 3.1 / 4.0 |

The earlier open question is answered: with its index the original scrolls as
fast as the bidi one, but the index costs twice the layout and is not needed.

## Inside the class, hosted AROS

`dtview cost`: a real object in a window, the drawing of the system included.
There is no class with the original compositor. "+" is the class built with
the prototype.

| | Resize, ms: text now / + | Resize, ms: rich now / + | Jump, ms: text now / + | Jump, ms: rich now / + | Memory, KB: text / rich |
|---|---:|---:|---:|---:|---:|
| en | 1219 / 1206 | 422 / 369 | 11.3 / 16.5 | 1.2 / 1.1 | 4032 / 3554 |
| table | 823 / 721 | 241 / 210 | 27.4 / 25.3 | 1.4 / 1.1 | 2516 / 4397 |
| code | 579 / 555 | 102 / 105 | 12.4 / 10.3 | 10.8 / 11.0 | 1185 / 1265 |

- One run each; the jumps of the text vary between runs by up to a half.
- The text path is the cheapest to lay out and the dearest to show: the
  system draws each run of text with a call of its own.
- The text layout alone takes 29 ms for en in `costs.c`. Where the rest of
  the 1.2 s goes was not traced then; [it is now](#the-12-seconds-explained). It is not the peak of memory: the prototype,
  which removes it, changes nothing here. A hosted window may exaggerate it,
  so this says nothing about a machine with bitmap fonts and a blitter.

## Code size

Program with one path only, hosted AROS, statically linked, code and data:

| | Size | More than the line above |
|---|---:|---:|
| Text | 164 KB | |
| Cairo original | 3749 KB | 3585 KB |
| Bidi | 3894 KB | 145 KB (4%) |

Our own code of the bidi compositor is 43 KB for i386, beside 32 KB of
`amdt_cairo.c`, which serves both. Not measured: m68k.

## What bidi costs on left-to-right text

Own time of each stage of the bidi compositor as it is, Linux:

| Stage | en | pt |
|---|---:|---:|
| Levels and runs (SheenBidi) | 13% | 14% |
| Graphemes and line breaks (libunibreak) | 14% | 14% |
| HarfBuzz itself | 33% | 28% |
| Our wrapper of HarfBuzz | 10% | 14% |
| Items by script, style and font | 21% | 21% |
| Fitting, display text, caches | 9% | 10% |

So bidi is not what makes it slower than the original. It shapes 2.2 to 2.8
times the text it shows, since each line is proved by a candidate that does not
fit, and it shapes whole lines, where the original measures each distinct word
once. On 1000 plain words the guess halves the probes (667 to 334) and cuts the
text shaped from 8661 to 3666 bytes. With both reductions the bidi part falls
to about 7%.

What remains against the original "+" on prose is a factor of 2 to 4: 97
against 32 ms for 340 KB, 186 against 44 for 371 KB, 3.9 against 1.7 for 16 KB.

## Coverage and maintenance

| | Text | Cairo original | Bidi |
|---|---|---|---|
| Heading sizes, cells, code colours | no | yes | yes |
| Arabic, Hebrew | `?` | document refused | shown |
| Character no font has | `?` | document refused | visible substitute |
| Combination across style boundaries | no | no, words are shaped apart | yes |
| Break rules | spaces | spaces; CJK inside a word | Unicode line breaking |
| Caret and selection by keyboard, cancel | no | no | yes |
| Document of one huge list | fine | the prototype keeps it whole | remade by item |
| Own libraries beyond Cairo's | none | libunibreak | libunibreak, SheenBidi |

## Reading of the results

1. The original was judged too harshly before. With the same care it lays out
   prose 2 to 4 times faster than the bidi compositor, in similar memory.
2. It cannot become the only one. To show Arabic or Hebrew it needs whole
   paragraphs, lines shaped in visual order and their caret geometry, and that
   is the bidi compositor. Keeping it as a quick path beside the other would
   mean two layouts, which the goal of one architecture excludes.
3. The text path stays what it is: the contract of the superclass, printing
   and contingency. Its peak of 40 MB for 340 KB of text is a defect worth
   correcting whatever is decided, since the contingency runs when memory is
   short.
4. The bidi compositor still has room. With both reductions, breaks and items
   are 38% of its time on pt, and plain Latin text needs little of either;
   measuring by word, as the original does, was not tried in it.
   A large code block is rebuilt whole when it returns to view.

Recommendation, for the owner to decide: keep the bidi compositor as the single
rich architecture; bring into it the guess of breaks and the left-to-right
shortcut, and into the text path the layout by block; then retire the original
under the conditions already set. Until that decision nothing is removed.

Open: m68k and big-endian, where the ratio between paths may differ and Cairo's
floating point counts; the 1.2 s above; memory on a 32-bit system.

# After the convergence

Measured 2026-12-19 on branch `build-profiles`, same documents and conditions.
"Product" is the code of the profiles. "Original +" is the prototype above,
which was not brought in: its gain, measuring words once, now works in the
shared compositor, and keeping its blocks as well would be a second cache for
the same purpose.

## The 1.2 seconds explained

They were ours. [`trace.py`](../research/compositor-comparison/trace.py) timed
each step of a resize of en in the class with text rows:

| Step | Before | Now |
|---|---:|---:|
| Layout of the rows | 1125 ms | 30 ms |
| Line structures for the superclass | 0.5 ms | 0.5 ms |
| `GM_LAYOUT` of `text.datatype`, start of the process, notifications | 0.3 ms | 0.3 ms |
| Drawing, for each of two | 4 to 10 ms | 4 to 10 ms |
| Wait until Intuition handles the next resize | up to 100 ms | up to 100 ms |

The layout asked whether it had been cancelled for every unit of text, 774,000
times. The question is `SetSignal()`, about 1.4 us on hosted AROS. `costs.c` has
no cancellation and did not show it. Now it asks 4,353 times. The rich view had
the same defect in a smaller degree: 19,000 questions that also gave away a
semaphore.

Two things remain, and they are of AROS:

- **About 100 ms for any resize by a program**, also for a document laid out in
  1 ms. So `resize_ms` of `dtview cost` moves in steps of 100 ms and cannot
  compare compositors. The earlier table "Inside the class" contains it.
- **Scrolling text costs 10 to 30 ms a view.** `text.datatype` calls `Text()`
  for each run. One call takes 155 to 550 us with the outline font of the hosted
  system, also for 5 characters, where `RectFill()` takes 5 us
  ([`drawing.c`](../research/compositor-comparison/drawing.c)). Why `Text()` is
  that slow was not traced.

## Layout, ms

| Linux, first layout / mean of seven widths | Text | Original + | Product |
|---|---:|---:|---:|
| en | 21 / 22 | 32 / 14 | 50 / 48 |
| pt | 27 / 28 | 43 / 20 | 104 / 83 |
| table | 12 / 13 | 17 / 12 | 36 / 5 |
| code | 7 / 7 | 14 / 10 | 36 / 0 |
| small | 0.7 / 0.8 | 1.8 / 0.5 | 2.6 / 2.4 |

The product was 159, 258, 86, 34 and 6.2 before this work. On prose it still
takes 1.6 to 2.4 times the prototype for the first layout, and 3 to 4 for a new
width: it looks for break and grapheme positions in all text, and each paragraph
is laid out with every script in mind.

## Inside the class, again

Hosted AROS, median of the resizes, measured around the layout, ms:

| | en | pt | table | code | small |
|---|---:|---:|---:|---:|---:|
| Text rows | 31 | 42 | 21 | 10 | 1.6 |
| Rich, before the rare questions | 102 | 171 | 69 | 0.2 | 4.0 |
| Rich | 64 | 127 | 19 | 0.1 | 3.3 |
| Rich, drawing a view | 1.0 | 2.0 | 1.0 | 6.1 | 1.4 |

`cairo` and `bidi` do not differ on these documents beyond the noise.

## Memory, KB (Linux)

| Peak while laying out / kept | en | pt | table | code | small |
|---|---:|---:|---:|---:|---:|
| Text | 1070 / 704 | 1567 / 896 | 449 / 320 | 688 / 352 | 175 / 28 |
| Original + | 986 / 907 | 1976 / 1425 | 752 / 621 | 906 / 906 | 314 / 311 |
| Product | 851 / 646 | 934 / 661 | 1932 / 1248 | 3786 / 2439 | 297 / 47 |

## Reading

The convergence asked for is viable, and done: one compositor with the strategy
of the original for what it can prove, and the exact search for the rest, with
the same lines and pictures. It is 2 to 3 times as fast on prose and tables as
before, but not as fast as a compositor that only knows left-to-right text. The difference,
20 to 60 ms for documents of 350 KB on this machine, was judged too small for a
second compositor. On a slow processor it may not be: that is for m68k to show.

## What is left

Where the product spends its first layout (`profile.c`, Linux, width 620):

| | en, 340 KB | pt, 371 KB |
|---|---:|---:|
| Shaping words: HarfBuzz and our wrapper | 27.6 ms | 44.9 ms |
| Fitting lines | 11.7 ms | 20.0 ms |
| Graphemes and breaks, libunibreak | 8.9 ms | 25.1 ms |
| Display text of each paragraph | 4.8 ms | 7.3 ms |
| Levels, items, page | 5.1 ms | 11.6 ms |
| Total | 57.9 ms | 108.8 ms |

Candidates, best first. None is needed for correctness.

| What | Gain | Cost | State |
|---|---|---|---|
| A word table that grows with the text. en has about 10,000 distinct words and pt 16,000, for 2048 places, so most are measured again at every width. This is the greatest difference from the prototype, which keeps them all | 16,384 places: en 52 to 42 ms, resize 45 to 28; pt 109 to 94, resize 87 to 68. Same lines at every size | 670 KB for such documents, where the page itself keeps 650; none for small ones | tried; left out for memory. 2048 places stay for now |
| Keep display text, breaks and levels of a paragraph for the next width, or the breaks alone | up to 23% of pt and 15% of en, on resize only | one byte for each byte of text, for breaks alone | not tried. Not a second cache of words |
| Take accents and typographic quotes past libunibreak, as plain Latin already is | part of the 25 ms of pt | more rules of our own, to be proved against the provider | not tried |
| Use one HarfBuzz buffer again for all words | part of our wrapper, 11% | an owner for the buffer | not tried |

Not transferable: the prototype never looks for breaks beyond spaces, keeps no
text for paragraphs and knows no right-to-left text. What it saves there is
coverage that the product must have.

For the word table, two ways are to be looked into when other systems have been
measured: a size chosen from the memory that is free and from the document, and
a limit set for each build profile. Either must keep what is tested now: the
table changes time only, never the lines or how much text can be shown.

# On m68k

2026-12-24. An emulated A3000: 68030 at 25 MHz, 4 MB of chip and 64 MB of fast
memory, a graphics card, a screen of 800x600 in 16 bits. `dtview cost`, the same
program and documents as on x86-64, mean of five drawings; all classes in the
same conditions, by `TARGET=m68k research/compositor-comparison/class.sh`.

**The emulator is optimistic**: some instructions take far less than on a real
68030. The times are a lower limit and serve to compare the columns. Memory does
not depend on it. No real machine has been measured.

| | [new view](native-graphics.md) | `native` as text, before it | `md4a.datatype` | `ascii.datatype` |
|---|---:|---:|---:|---:|
| render.md, 1.7 KB: memory | 43 KB | 45 KB | 92 KB | 8 KB |
| layout for a new width | 0.83 s | 1.33 s | 0.82 s | 0.46 s |
| scroll by a jump | 0.06 s | 0.23 s | 0.30 s | 0.14 s |
| portable-bidi-wrap.md, 10 KB: memory | 109 KB | 118 KB | 266 KB | 21 KB |
| layout for a new width | 1.06 s | 2.52 s | 1.72 s | 0.53 s |
| scroll by a jump | 0.31 s | 0.47 s | 0.77 s | 0.36 s |
| big.md, 100 KB: memory | 1878 KB | 2430 KB | 2230 KB | 326 KB |
| layout for a new width | 2.9 s | 39.3 s | 5.0 s | 0.47 s |
| scroll by a jump | 0.25 s | 0.53 s | 0.36 s | 0.31 s |

"Layout for a new width" includes drawing. `ascii.datatype` shows the source of
the file and formats nothing: it is the least that a text class costs.
`md4a.datatype` is the one of upstream pull request 2847, at `34f1049a15`.

- The new view needs less memory than the text and than `md4a.datatype` with all
  three documents, and scrolls faster than both. Its layout takes as long as that
  of `md4a.datatype` with the smallest one and about 0.6 of it with the others.
- The 39 s of the text came mostly from asking the system for memory for every
  cell of a table. With that corrected the same text takes 9.3 s.
- Opening 100 KB takes 8.8 s, of which a layout is 2.9 s, against 11.1 s in
  `md4a.datatype`.

## The rich profiles

They showed an empty window because of a defect in the compiler library of AROS,
not for being slow: [atomic operations](aros-bugs-and-limitations.md#atomic-operations-of-m68k-never-end-seen).
With our way round it they work, with the right colours and letters. render.md,
inside the class, against `native`:

| | `native` | `cairo` | `bidi` |
|---|---:|---:|---:|
| First object of a program, fonts included | 2.3 s | 29.2 s | 30.9 s |
| Later ones | 1.8 s | 10.9 s | 11.7 s |
| Layout for a new width | 1.3 s | 7.9 s | 9.3 s |
| Scroll by a jump | 0.23 s | 4.5 s | 4.4 s |
| Memory of the object | 45 KB | 116 KB | 116 KB |

They are correct there but not usable: every scroll takes seconds. On a faster
m68k (68060, emulators, FPGA) it may be otherwise; none was measured. This is why
classic Amigas get a view of their own.

Still to be measured: the stack, and the two larger documents in the rich
profiles.
