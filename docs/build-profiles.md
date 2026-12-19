# Build profiles

Date: 2026-12-19. One DataType, one public contract, one source; the profile is
chosen when the class is built and never at run time.

```sh
make -f native/Makefile PROFILE=native|cairo|bidi    # default: bidi
tests/qualify.sh                                     # the matrix, all three
```

| | native | cairo | bidi |
|---|---|---|---|
| Drawn by | `text.datatype` | our view, Cairo | our view, Cairo |
| Libraries linked in | none | Cairo, Pixman, HarfBuzz, FreeType, libunibreak | the same and SheenBidi |
| Code and data, hosted x86-64 | 165 KB | 3487 KB | 3568 KB |
| Our own code, compiled for i386 | 48 KB | 144 KB | 145 KB |
| Heading sizes, cells, code colours, active links | no | yes | yes |
| Accented Latin, Greek, Cyrillic | ISO-8859-1 only, else an equivalent or `?` | yes | yes |
| Hebrew, Arabic and the like | `?` | a visible mark for each grapheme | yes |
| Character no font has | `?` | the same mark | the same mark |
| Screens under 15 bits, no fonts, little memory | normal use | shown as text | shown as text |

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
measured reason to prefer `cairo` to `bidi`.** One may come from m68k. Until
then `cairo` costs almost nothing to keep, and the real alternative is `native`.

The original compositor (`amdt_cairo_page_build`) stays in the tree as a
reference; no profile uses it for pages.
