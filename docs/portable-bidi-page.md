# Portable bidirectional document composition

> Checkpoint record. Limits, refusals, spacing and fitting have changed since:
> see [the page compositor as it is now](bidi-compositor.md).

Checkpoint: 2026-12-18. Extends the [retained bidirectional scope
geometry](portable-bidi-geometry.md) to a **separate experimental page
profile**. No default page/viewer, native AROS class, SDK or graphics
port is replaced. No native gate is accepted here.

**Subsequent checkpoint:** [literal-block integration](portable-bidi-literal.md)
added code and inert HTML with the original restricted LTR layout,
syntax, copy controls and cross-entry selection. The later [Unicode literal
source-inspection profile](portable-unicode-literal.md) adds locally shaped
RTL letters and visible labels. The rejection described below is historical.

## Compositor and contracts

- `amdt_cairo_bidi_page` owns a retained display projection and shaped
  scope for each paragraph, heading, explicit tight-list inline group
  and table cell, in semantic traversal order. The document and font
  objects remain borrowed; the font portfolio is copied.
- Use whole-scope automatic paragraph direction (LTR when no strong
  direction); preserve the existing shaping/style/fallback contracts.
  Layout composes pixel origins and local 26.6 advance geometry.
  Headings use the existing heading fonts. Nested quotes, ordered and
  unordered lists, task markers and thematic rules have structural
  placement. List markers use the explicit regular face, measured
  HarfBuzz advance, and fixed left-side structural indentation; not a
  locale-dependent RTL list-marker policy.
- Tables use independent column fitting. Initial equal nominal
  columns have an 80 px minimum including padding. Build each cell
  with its own projection and directional shaping; increase each
  column to accommodate the largest committed indivisible overflow,
  then refit if its width changes. A row uses the maximum cell height;
  retain padding, empty cells, header styling, grid and one column
  rectangle per cell. Explicit left/center/right alignment overrides
  natural paragraph direction using the same wrap-origin function
  for painting and hits. No synthetic textual column separators are
  rendered. If a refit still overflows its assigned column, fail
  atomically instead of drawing across a neighbor. Cap columns at 64
  and individual fit width at 4,096 px; table width can exceed the
  viewport and is horizontally scrollable. This is not the legacy
  two-pass preferred-width sizing algorithm.
- Scope drawing is shared with the existing retained scope entry
  point, with independent x/y origins and no intermediate bitmap
  per paragraph. Cell interiors clip glyph overhangs; no guessed
  ink-index culling yet. Draw a white ARGB32 viewport and structural
  backgrounds, then retained glyph plans, selection and optional
  caret. Scroll coordinates are document pixels; the image limit is
  4,096 px per axis and page extent/scroll limit is 1,048,576 px.
- Nearest caret selects the nearest nonempty scope/cell box then uses
  local shaped geometry. The later [vertical navigation and drag-scroll
  checkpoint](portable-bidi-vertical-drag.md) supersedes the original
  Manhattan distance with vertical-flow priority, then horizontal
  distance (ties first in semantic order). Empty cells retain their place in the
  table but have no semantic caret. Exact link hits require a real
  advance box within a visible viewport; ID yields the existing
  action intent, never performs an opener. Both axes of scroll are
  applied. Heading anchor Y is resolved against the current page.
- A pair of page positions produces a document-level semantic
  selection. Same-scope pairs retain the previous dual-affinity
  contract; cross-scope pairs normalize semantic endpoints.
  Intersect the selection with each display interval, map partial
  collapsed gaps conservatively and draw local selection rectangles.
  Copy continues to use the existing logical semantic API; preserves
  block newline and table tab separators, including an empty cell.
  Reflow restores a caret by stable block/group ID, display offset
  and affinity; first exact stop if ambiguous. Document identity must
  remain unchanged. No click/drag controller or history is wired.
- Scope and page rendering use serialized Cairo. All builds/render
  functions publish output on success only. Bounds: 2,048 scopes,
  16,384 cumulative committed line fits, 524,288 cumulative committed
  glyphs, 65,536 probe calls, 64 MiB candidate input (including table
  refits), 4,096 structural decorations and traversal depth 128.
  Lowerable aggregate fit limits and cooperative cancellation flow
  into each projection/wrap. Provider analysis is checked between
  scopes and remains independently bounded. No native memory or
  allocator-injection qualification implied.

## Explicit scope limitations

The existing LTR page profile retains code highlighting, fenced code
copy buttons and inert HTML handling. The new profile **rejects code
and HTML blocks in a document atomically**, rather than silently
dropping them or claiming parity with the existing renderer. Inline
code inherits the existing restricted Unicode/shaping policy. Image
alt-text only; no picture decoding/network fetch. This is a deliberate
implementation checkpoint, not a drop-in replacement. Whole-document
viewer integration continues in the subsequent [literal](portable-bidi-literal.md),
[controller](portable-bidi-viewer.md) and [vertical/drag-scroll](portable-bidi-vertical-drag.md)
checkpoints; native input and OS bindings remain open.

## Verification

Run `make BUILD=build/bidi-shape test-bidi-page` after fetching pinned
parser, Unicode and bidi dependencies, with the existing host fonts and
Cairo/HarfBuzz packages.

Five focused test groups, normal and ASan/UBSan:

1. Hierarchy: 11 semantic scopes, six tight-list groups, nested quote
   and ordered/task lists, two headings, rule, logical order stable;
   at requested width 320 -> 180 px, page height 379 -> 416 px.
2. Cross-scope reverse drag selects 26 exact UTF-8 bytes across two
   paragraphs (Latin/Hebrew and Arabic/Latin), 2,767 changed pixels
   confined to the selected scopes; same semantic range and copy after
   width change.
3. Three table columns with L/C/R alignment, including RTL; a long
   indivisible word expands a 270 px requested page to 501 px.
   Same column rectangles across rows; no overlapping advance boxes.
   Empty cell retained, exact logical tab-separated copy including
   double tab for an intervening empty cell; horizontal viewport crop.
4. Seven exact scrolled hits, including inside table cells; internal
   heading Y 332 -> 415 px after reflow (370 -> 235 px width).
   Repeated full-page raster is pixel-identical, verify actual dark
   glyph pixels in each nonempty scope (not just highlight/position
   metadata). Four viewport comparisons: three exact, one differs
   at one pixel with maximum channel delta 2/255. Bound differences
   to 0.1% + 1 pixel and max 4/255 to allow Cairo/FreeType antialias
   rounding at clip edges; no claim of universal byte-identical
   viewport crop.
5. Aggregate scope/line/probe limits, cancellation after partial
   construction, rejection of code/HTML, blank document, invalid
   scroll all fail or render atomically as appropriate.

Normal and sanitized `markdown-bidi-page.png` share SHA-256
`ba117b517e7b940a45194a4372867bc99261c144b8587f085f3423c325812889`.
CI uploads `markdown-bidi-page-preview`. Pixel metrics and hash are
local evidence, not cross-platform golden requirements.

Regression: **121** focused normal groups (116 prior + five new),
91,707/91,707 bidi character, 1,187/1,187 grapheme, display differential
703/703 inputs (968 scopes), semantic oracle 691/703 + one crash-only
+ 11 known differences, zero new findings. Optional host groups and
bidi corpus passed ASan/UBSan; local leak detection disabled, CI retains
it. Latin demo, directed line, wrapped scope and selection preview
retain their previous exact local hashes. Previous geometry checkpoint
CI completed successfully.

## Next gates

1. The [literal-block integration checkpoint](portable-bidi-literal.md)
   reuses existing code/inert HTML layout/raster, tabs, overflow, syntax,
   selection and copy controls inside the compositor. The [Unicode literal
   checkpoint](portable-unicode-literal.md) adds source-inspection shaping
   and labels; full UTS #55 policy remains open.
2. The [controller](portable-bidi-viewer.md) and [vertical/drag-scroll](portable-bidi-vertical-drag.md)
   checkpoints integrate per-instance gestures, keyboard primitives, selection,
   scrolling, reflow and same-document history. Native key/focus/timer binding,
   clipboard, opener, cross-document history and picture policy remain separate.
3. Measure and bound large-document viewport traversal and memory,
   complete class-based BidiTest/full line-break conformance and
   provider/format-control coverage. Test native x86-64 and big-endian
   m68k. Cairo mutex/Pixman TLS and DataTypes integration remain
   independent gates; no upstream changes.
