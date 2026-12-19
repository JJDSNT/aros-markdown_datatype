# Portable bidirectional caret, selection and link geometry

> Checkpoint record. Limits, refusals, spacing and fitting have changed since:
> see [the page compositor as it is now](bidi-compositor.md).

Checkpoint: 2026-12-18. Optional host proof over a **single logical display
scope**, extending [bounded Unicode line fitting](portable-bidi-wrap.md)
and [directed shaping](portable-bidi-shape.md). Neither the existing
whole-document Cairo viewer nor the native AROS DataType is switched to
this profile.

## Geometry contract

- Build from the committed wrapped plan and the exact live display that
  produced it. Copy visual line/cluster/stop data; the wrapped glyph plans
  can be freed independently. The display remains borrowed.
- Each contiguous equal HarfBuzz cluster in a visual shaped item gets a
  single advance box; resolve its logical UTF-8 byte interval from the
  item's direction and cluster boundaries. Check exact coverage of visible
  bytes and exact visual advance totals. Never compute caret positions
  from codepoint counts or guessed pre-shaping metrics.
- Shared line origin implements fitting RTL right alignment and
  LTR/overflow left alignment consistently for geometry and raster.
  Coordinates are content-relative 26.6 pixels. Advance boxes are not
  glyph-ink extents. A ligature or grapheme is visually indivisible; an
  external scalar-aligned range intersecting it paints its entire box.
- Preserve both BEFORE/AFTER affinities. Identical consecutive
  (line, x, logical offset) stops merge affinities; distinct logical offsets
  at the same x or a logical offset at distinct x positions do not merge.
  Visual traversal follows increasing x, then the next physical line.
  Zero-advance clusters and consumed gaps/separators retain logical
  positions but have no independent highlight or link area. Empty scope
  has no stops; a mandatory blank line has logical start/end stops.
- Nearest-caret hit clamps to a physical line, then a visible cluster
  edge (midpoint tie goes right, line-gap tie goes to the next line).
  Exact link hit instead requires a nonzero advance and half-open line
  and cluster box. Mixed semantic ownership within an indivisible
  grapheme does not produce an unsafe link target. Returned link IDs are
  routing metadata, not authorization to open a URI.
- Logical range derived from two visual endpoints is normalized;
  semantic copy uses display/source mapping, not left-to-right visual
  traversal. Adjacent selected boxes merge only on the same line;
  one logical range can yield several disjoint visual rectangles.
  Insufficient rectangle capacity reports the required count without
  partial output. Reflow invalidates stop IDs; restore from offset and
  affinity (enumerate matches if ambiguous). A ligature interior may
  have no exact visual stop.
- Bounded by the existing 65,536 display-byte and 2,048 line limits:
  at most 65,536 clusters and 135,168 stops (two per cluster plus two
  per line). Allocation is based on counted clusters and bounded stop
  capacity, not a fixed worst-case array. Line lookup is binary;
  cluster and stop scans remain bounded linear. Native memory costs and
  allocation-failure injection remain to be measured.

## Retained Cairo scope

Build once per width; retain wrap and geometry, borrow display/font
portfolio (not the analysis object), then rasterize repeatedly with
optional logical selection and visual caret. Draw highlight backgrounds
before glyphs and a one-pixel caret; map pointer viewport pixels using
the same inset, line origin and advance geometry. Exact link hit is
clipped to the viewport. The original line and wrapped-scope entry
points retain their prior behavior. No scroll offset, whole-document
composition, gesture state, keyboard focus, opener or clipboard side
effect is implemented here.

## Evidence

Run after `make deps unicode-deps bidi-deps`, with the documented host
fonts and optional Cairo/HarfBuzz development packages:

```sh
make BUILD=build/bidi-shape test-bidi-shape test-bidi-wrap test-bidi-geometry
```

Six new focused groups pass on the host, normally and with ASan/UBSan:

1. Mixed Latin/Hebrew with link: one logical selection gives two disjoint
   visible rectangles and six exact logical UTF-8 bytes on reverse drag.
   Exact link hits, invalid scalar endpoints and insufficient rectangle
   capacity covered.
2. At logical display offset 4, BEFORE and AFTER are rendered at x=2427
   and x=4126 (26.6 units, about 37.92 and 64.47 px), mapping to distinct
   semantic leaves. Traverse all stops both ways and clamp extreme
   pointer coordinates.
3. Consumed whitespace and mandatory newline have logical stops but no
   separate painted rectangle; full ten-byte selection copies exactly.
   Restore a logical edge after a width change, including line affinity.
4. Latin ffi ligature is indivisible, cross-style combining sequence
   suppresses ambiguous link ownership, empty and mandatory blank lines
   handled.
5. Reject a different projection identity even for the same text.
   Test-only in-memory reference SFNT with zero advances verifies
   distinct logical stops at one position, no rectangle and no link hit
   for a zero-width linked glyph. No source font is modified on disk.
6. Retained Cairo mixed-direction scope: 300/100 px reflow, retained
   rendering after releasing analysis, exact viewport hit and clipping,
   repeat pixels identical, 1,104 changed selection pixels, 19 changed
   caret pixels, zero selection changes outside the expected boxes.

Normal and sanitized `markdown-bidi-selection.png` match locally:
SHA-256 `cc25b2d79a79a8496cddb7b39eb2ae002d2a3b934458b25727db34fe660e0483`.
CI uploads `markdown-bidi-selection-preview`. Metrics/hashes are local
evidence, not cross-platform golden values.

Normal regression: 96 earlier focused portable/optional groups + seven
directed-line + seven wrapped-scope + six geometry groups = **116**;
Unicode BidiCharacterTest 91,707/91,707; grapheme 1,187/1,187;
display differential 703/703 inputs (968 scopes); semantic oracle
691/703, one crash-only pass, 11 documented differences, zero regression
findings. Optional Cairo/HarfBuzz, Unicode, bidi corpus and the new groups
also pass ASan/UBSan. Local leak detection disabled as in previous host
runs; CI enables it. Previous reflow checkpoint CI passed. Latin demo,
single bidi line and wrapped bidi preview retain their previous exact
local hashes.

## Remaining gates

- The [experimental bidi document compositor](portable-bidi-page.md)
  now combines headings, paragraphs, list groups, quotes, table cells and
  rules with scrolling, cross-scope selection/copy and anchor/link geometry.
  The [literal-block integration checkpoint](portable-bidi-literal.md)
  adds the original code/HTML layout, syntax, copy controls and literal
  caret restoration to that compositor. Restricted LTR literal policy
  and actual whole-page viewer integration remain open.
- Wire real pointer-down/move/up/cancel and click-vs-drag classification,
  keyboard focus/traversal, scroll-on-drag, link activation policy and
  history. A logical copy range is not yet native clipboard I/O; a link
  ID is not navigation. Decide whether to support ligature-internal
  caret placement later using reliable font evidence.
- Complete class-based bidi and full line-break conformance, explicit
  format-control policy, allocator-failure and memory/time tests, font
  discovery/emoji support, native hosted x86-64 and big-endian m68k.
- Keep native descriptor/class, Cairo-to-RastPort, clipboard/openers and
  independent Cairo mutex/Pixman TLS gates open. No changes to upstream
  libraries, SDK or other repositories.
