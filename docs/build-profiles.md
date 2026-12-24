# Build profiles

Date: 2026-12-19. One DataType, one public contract, one source; the profile is
chosen when the class is built and never at run time.

```sh
make -f native/Makefile PROFILE=native|cairo|bidi    # default: bidi
tests/qualify.sh                                     # the matrix, all three
```

| | native | cairo | bidi |
|---|---|---|---|
| Drawn by | our view, `graphics.library` and system fonts | our view, Cairo | our view, Cairo |
| Libraries linked in | none | Cairo, Pixman, HarfBuzz, FreeType, libunibreak | the same and SheenBidi |
| Code and data, hosted x86-64 | 232 KB | 3487 KB | 3568 KB |
| Our own code, compiled for i386 | 97 KB | 144 KB | 145 KB |
| Heading sizes, table borders, code backgrounds | yes | yes | yes |
| Code colours | no | yes | yes |
| Links inside the document, with mouse and keys | yes | yes | yes |
| Accented Latin, Greek, Cyrillic | ISO-8859-1 only, else an equivalent or `?` | yes | yes |
| Hebrew, Arabic and the like | `?` | a visible mark for each grapheme | yes |
| Character no font has | `?` | the same mark | the same mark |
| Screens under 15 bits, no TrueType fonts | normal use | shown as text | shown as text |
| Little memory | shown as text | shown as text | shown as text |

## Qualified scope

Linux and hosted AROS x86-64, 2026-12-19, by `tests/qualify.sh`. Every system
not in this table is a requirement of [A5](native-next.md#what-a5-needs).

| Criterion | Evidence | Result |
|---|---|---|
| Cancellation stops soon | `tests/cancel_latency.c`: 15 kinds of document of 256 KB, most of them one single block, text rows and rich view, asking as rarely as the class does | the worst case measured is about 50 ms between two questions on both systems, for a block of 256 KB without a break. **That is a measurement, not a guarantee.** Ordinary paragraphs, lists and tables stay under 3 ms on Linux; the clock of AROS moves in steps of 5 ms |
| The word table is no limit | `more_words_than_places` in `tests/test_bidi_wrap.c`: 20,000 distinct words, 18,471 lines | the same lines without the table, with 64 and with 2048 places, with one full of another text, and three times each |
| Work grows with the text, not faster | `tests/test_growth.c` counts operations for 16 KB and 64 KB of the same 15 kinds, so it does not depend on time or load | passes in both rich profiles; fails with the defect described below put back |
| Grapheme and line breaks | GraphemeBreakTest and LineBreakTest of Unicode 17 and 15.1 on the final code, and 400,000 random texts against libunibreak | both rich profiles, on both systems; 142 of 19,338 line-break cases differ, [known and listed](portable-unibreak-candidate.md): the strict CJ rule, and none other |
| Bidirectional algorithm | BidiCharacterTest 91,707 and BidiTest 770,241 cases | `bidi`: all, on both systems. `cairo`: not applicable, its adaptation is below |
| Same picture on AROS and Linux | the renderer tests and the documents of this repository | identical pixels |

Longest wait in ms after a cancellation, Linux, 256 KB in one block: one word 45,
a line of code 38, letters with 256 KB of combining marks 40 to 50, line breaks
24, Arabic 14, Cyrillic 11, CJK 10, accented Latin 7, a table cell 5. It grows with the
block and not with the document, so a larger block waits longer. Measuring this found a defect, now corrected: the end
of a stretch of text was searched through the whole paragraph at every line, and
a table cell of 256 KB took 15 s. It takes 55 ms.

`native` draws ISO-8859-1 through the system, so grapheme, line-break and
bidirectional conformance do not apply to it: its own rules are in
`tests/test_textrows.c`.

## What never changes

The source bytes. No profile refuses a document for what it cannot show: raw
save gives the source, and copying from the view gives the original characters,
marks included. A mark is never a wrong glyph, and the page counts them
(`missing` in its statistics; the user is not told the number yet).

## cairo: what happens to right-to-left text

Without the bidirectional algorithm every letter would come out in the order of
the file, which for these scripts is backwards: it looks right and reads wrong.
So each such grapheme gets the mark used for missing glyphs. `tests/test_ltr.c`
checks this for all 3047 characters of the classes R and AL of Unicode 17. Text
controls of direction have no effect. Inside code blocks letters are shown one
by one, as in `bidi`, since code never used the algorithm.

## How cairo and bidi converged

`cairo` is not the original page compositor. It is the compositor of `bidi`
built without SheenBidi (`BIDI=0`): two places in two files differ. The strategy
that made the original fast, measuring words once and adding, now works inside
it ([how](bidi-compositor.md#line-fitting)). Of 39 documents, the 37 without
right-to-left text have identical pictures in both profiles.

What this shows: for left-to-right documents both do the same work in the same
time, and the algorithm costs 81 KB, 2.3% of the class. **So far there is no
measured reason to prefer `cairo` to `bidi`, and that is no reason to drop it**:
it is decided when other systems have been measured, m68k first. Until then
`cairo` costs almost nothing to keep.

The original compositor (`amdt_cairo_page_build`) stays in the tree for history,
experiments and comparisons of speed; no profile uses it for pages.
