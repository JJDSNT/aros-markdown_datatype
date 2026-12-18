# GFM table layout — portable checkpoint

Date: 2026-12-18. Builds on [layout](portable-layout.md) and
[Cairo rendering](portable-rendering.md). This is the R4 table-geometry
portion and R5 bounds/robustness work, still without AROS execution.
The upstream MD4C parser and all graphics libraries are unchanged.

## Layout contract

Previously each parsed table cell was rendered as an independent
vertical block. The table now retains its row/column structure:

1. Measure each cell with a very wide logical viewport to obtain preferred
   content width and the maximum indivisible provider-unit advance.
   The latter is the conservative minimum; a completely empty cell
   receives at least one unit of content width.
2. Add configurable horizontal/vertical cell padding (4 layout units
   in the core, 6 pixels in the Cairo profile). Take the maximum minimum
   and preferred widths across each column.
3. Allocate column widths from minimum toward preferred, proportionally
   to the remaining flexible widths, using checked integer arithmetic.
   A rounding remainder is distributed left to right. Do not stretch
   beyond the sum of preferred widths. If the viewport is narrower than
   the sum of minimum widths, deliberately overflow horizontally
   instead of letting cells overlap or splitting a shaped unit.
4. Reflow each cell at its assigned content width using the existing
   word/inline-style layout. Align every cell line according to its
   Markdown left/default, center or right alignment. Merge the row into
   baseline bands, taking the largest ascent/descent per band. Cells in
   one row share a box height and remain vertically top-aligned.
5. Publish explicit immutable cell boxes (table/row/cell semantic IDs,
   column index, x/y/width/height, alignment and header flag) and
   a box index on each table fragment. The existing semantic tree is
   unchanged. Band lines are marked AMDT_LINE_TABLE with the row node
   as block. Fragment traversal is visual band order: within a table
   this is **not** logical source order for clipboard/selection.
   Source order remains available through the semantic tree.

The hit test retains binary search over vertically ordered nonoverlapping
line bands and horizontally ordered fragment advance boxes, including
wrapped links. Padding, inter-cell gaps and empty regions are not hit
targets. The table's full box width contributes to document width, so
horizontal scrolling can reveal overflowed columns. A narrow window
does not cause reparsing.

## Rendering

The Cairo profile paints header/body backgrounds and simple cell borders
before drawing glyphs and clips each fragment to its owning cell.
Header text remains bold; inline style and link identity use the existing
semantic mechanism. Geometric quantities remain in 1/64 pixel units.
During qualification, a few raster edge pixels differed between full and
scrolled table images at fractional baselines. The renderer now snaps
the **baseline only** to the nearest pixel (at most half a pixel
difference); advances and HarfBuzz offsets remain fractional and scroll
coordinates are integer pixels. The direct crop tests below pass with
this choice; this is not a guarantee across all Cairo/font versions.

## Limits and lifecycle

- Default max 64 columns/table and 20,000 cell boxes/document, configurable
  in amdt_layout_options (internal API). All temporary layouts and column
  buffers use the same allocator hooks, clean up on every failure, and
  do not publish a partial new layout. Previous layouts remain valid.
- Natural-width pass caps total measured fragments per table; each
  temporary cell is itself bounded by the layout limits. The reflow
  pass caps aggregate temporary row fragments and lines (conservatively,
  even when the merged band count would be smaller), plus the final
  layout arrays. Peak memory can include the existing layout, a row of
  cell layouts, and temporary word buffers; one cell can be allocated
  before the aggregate row cap is checked. Native stack/memory budgets
  are still to be measured.
- Cooperative cancellation checked during natural measuring, reflow,
  width allocation and band emission. Geometry and allocation arithmetic
  checked before addition/allocation; no clipping by truncating indices.
- This is a two-pass implementation, meaning text metrics are computed
  twice. Retaining shaped/natural-width runs and avoiding repeated
  measuring remains an optimization opportunity.
- Standard GFM tables, no HTML-style spans/merged cells, captions, column
  resizing handles, or full Unicode typography. The conservative LTR
  shaping restrictions, missing-glyph behavior, and atomic shaped-span
  policy from the prior checkpoints still apply. Links remain non-active.

## Evidence

Linux x86-64, the same GCC C99/HarfBuzz 10.2.0/FreeType 2.13.3/Cairo 1.18.4
environment as the preceding checkpoint.

- 17 semantic + 16 layout + 6 HarfBuzz + 7 Cairo = **46 test groups passed**.
  Existing tests remain, apart from replacing the former linear-table
  expectation with real row/column geometry.
- Left, center and right alignment, header flags, empty cells, common row
  heights, narrow reflow, horizontal overflow, link hit-testing, cell-limit
  and geometry rejection, table in quotes, multiple tables and aggregate
  document cap. 100 varied tables laid out twice at varying widths.
- Table allocation injection: 71 failure points verified with zero live
  allocations; cooperative cancellation and aggregate cell limit cleanly
  unwind. Existing 11 regular-layout and 8 model allocation injection
  points still pass.
- Horizontal scroll: test table requires a 283-pixel outer width in a
  160-pixel page. A 120-pixel-wide viewport matched all 18,480 pixels of
  the corresponding full table crop. The non-table 15,000-pixel crop
  remains identical. Local ASan/UBSan passed for all four test targets and
  the demo (LeakSanitizer disabled locally due to the recorded host
  restriction; the existing GitHub Actions retains leak checks).
- Historical fixture (before the [code checkpoint](portable-code.md)):
  `make render-demo` produced a 620x874-pixel
  image with 31 line bands and 215 measured fragments. Local PNG SHA-256:
  `63d2ce4f3e60d1fabcd7901dcd2b2baccc38d0f38655b81d96aaeeeecab8f20d`.
  The CI render artifact is generated rather than checked into Git.

## Next

Improve full Unicode shaping/segmentation/bidi, including a real font
fallback strategy and safe line breaks. The [conformance checkpoint](portable-conformance.md)
adds the pinned CommonMark/GFM examples, fixes inline-code pipe escapes in
tables and records upstream table grammar gaps. Optimize measured/positioned glyph
runs and memory. On native AROS, add the descriptor/BOOPSI/MultiView
adapter and qualify the Cairo/Pixman synchronization, bitmap bridge and
big-endian targets. No native gate is declared accepted here.
