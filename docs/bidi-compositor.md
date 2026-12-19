# The page compositor as it is now

Date: 2026-12-19. The `portable-bidi-*` documents record the checkpoints that
led here; where they differ, this one is current.

## Size

The former ceilings (blocks, lines, probes, glyphs, 64 KiB per paragraph and
others) are gone. Arrays grow with the document and every count defaults to
`AMDT_UNLIMITED`. A caller may still set a lower budget, and exceeding it fails
the whole operation, cleanly. What remains has a reason:

| Limit | Reason |
|---|---|
| 32 MiB per paragraph or line (`AMDT_SPAN_LIMIT`) | offsets and 26.6 positions in 32 bits |
| page size in pixels | 26.6 positions in 32 bits |
| nesting depth 128 | recursion, that is, stack |
| source size of the parser options | operating budget, set by the caller |

## Memory: measures stay, glyphs do not

A page keeps for each block only its measures and its semantic range. Glyphs,
caret stops and the display text are remade when a view, a hit or a caret
needs them, and live in a cache with a bound in glyphs (`cache_glyphs`, 8192 by
default, or twice what the last view needed). The cache is disposable: pages
with it unlimited and at its minimum give the same pictures, carets and
selections. `amdt_cairo_bidi_page_box()` results are valid until the next call
on the page. Drawing skips blocks and lines outside the view.

## Line fitting

A line is the longest legal candidate whose exact shape fits. The search
shapes a candidate and uses its measured width to choose the next one, by
proportion and then by halves. This assumes that width grows with the text,
which Unicode does not promise: ligatures, joining, kerning, marks and
zero-width characters can break it. The assumption is therefore checked: a test
compares every line with the former exhaustive search on Latin ligatures and
kerning, Arabic, Hebrew with points, combining marks, zero-width and soft-hyphen
breaks, CJK, Devanagari, emoji and mixed styles, at 48 widths. If a text exists where
they differ, the line still fits and loses nothing; only the break moves.

### Adding words

Most lines of Latin text need no search. Each word is shaped once, between two
spaces, and kept in a table of at most 2048 words (about 110 KB; more words are only measured again), which passes to
the next width. When HarfBuzz reports that it is safe to break on both sides,
the width of a line is exactly the sum. Anything else (other scripts, marks,
kerning across the space) goes to the exact search above. A test compares 7307
lines in three modes. Lines are shaped only when shown.

Text that can only have level 0 does not go through SheenBidi, and plain words
do not go through libunibreak. Tests compare both shortcuts with the libraries:
all 1,112,064 characters, and 400,000 random texts.

## Tables

Columns are as wide as their content. When that does not fit, they shrink in
proportion down to their widest indivisible unit; below that the page becomes
wider and scrolls, and no text is cut.

## Resizing

`amdt_bidi_page_options.previous` gives the page being replaced. A block that
did not wrap there and still fits keeps its measures, and code blocks always
do; a block that wrapped is fitted again. The result equals a page built from
nothing, which a test checks at seven widths.

## Characters no font has

They never refuse a document. Each grapheme without a glyph is drawn as a grey
box (or U+FFFD, or `?`), keeps its bytes for copying, and is counted in the
page statistics. Format characters are invisible. Any script is accepted; a
grapheme may come from a fallback font when no face has the whole run.

## Views of part of a page

A view equals the same part of the whole page, except in lines the edge of the
view cuts: there Cairo composes the glyphs by another route and can lose a
column of antialiasing (up to 19 pixels of 27000 in the tests). It happens
equally with no skipping on our side.
