# Vertical caret navigation and selection drag-scroll

Date: 2026-12-18. Extends the [bidirectional portable viewer
checkpoint](portable-bidi-viewer.md) using its original shared controller.
Host implementation only; does not add native AROS event handling, a
timer task, clipboard/openers, or any dependency on another AROS project.
The preceding checkpoint's GitHub Actions run 50376436594 succeeded.

## Vertical navigation

- `amdt_cairo_bidi_page_caret_point` returns an exact document-space
  26.6-pixel position (not the enclosing rounded pixel rectangle).
- `amdt_cairo_bidi_page_vertical` accepts the current retained stop,
  direction (-1/+1) and preferred X in 26.6 pixels. Consider the nearest
  physical line top strictly above/below the current line. Select the
  caret nearest the requested X; ties favor the right coordinate,
  then the first stored stop at that coordinate. Prefer the previous
  semantic affinity when the new stop supports both.
- For a GFM table row first choose the selectable cell whose half-open
  horizontal bounds are nearest the preferred X. Empty cells have no
  caret. This prevents a wrapped taller adjoining cell from pulling
  the caret sideways out of a short column. When the chosen cell has
  no further line in the direction, consider the next eligible row
  or scope. Table traversal is geometrical, not spreadsheet-cell editing.
- Binary-search the existing ordered stop arrays per candidate scope:
  no new glyph shaping, allocations, or unbounded scan of the glyphs on
  every key press. Work is bounded by the retained scope count and
  logarithms of the per-scope stop counts. This is not yet a measured
  native latency gate.
- `amdt_viewer_bidi_vertical` preserves the exact preferred X over
  consecutive Up/Down primitives, including through short/blank literal
  lines. Shift extension uses the shared logical anchor. A horizontal
  step, valid pointer press, explicit selection/caret setting, or
  successful width reflow resets the goal; a failed reflow preserves
  it. From the absent caret, use the same initial visual-edge contract
  as horizontal movement. A document-edge move is a no-op. Reveal the
  caret with clamped scroll, without pushing history.

## Selection drag scrolling

`amdt_viewer_drag_scroll(viewer, x, y)` works with the original LTR
and experimental bidi modes. The caller must own primary-pointer capture
and invoke this API on its chosen timer cadence while the pointer is
outside the viewport. The normal pointer-move API still only snaps to the
visible edge; release does not add an implicit scroll tick.

Each requested axis scrolls by one pixel on its first outside pixel and
increases by one per four additional pixels up to 48 px per tick.
Clamp to natural extents even for INT32_MIN/MAX pointer input. Inside
the viewport, during no live press or when selection cannot start
(e.g. code copy control), no scroll occurs. Retain the original drag
anchor and resolve the endpoint at the new viewport edge. Commit the
selection and scroll together after obtaining a valid range; ordinary
manual scroll still cancels the pending gesture. Scrolling vertically
updates the current history location to a pixel position, not a new
entry. A link-origin drag never opens the link even if it returns to
the original press position.

This exercise exposed a real bidi page hit-test bug: using Manhattan
distance to choose a scope could snap a pointer on narrow prose to a
distant wide code block when scrolled to the right. Choose nearest
vertical flow first, then horizontal distance (table cell bounds for
a row). Link/button hit testing remains exact and independent.

The acceleration curve and maximum are provisional host policy, not
native timer or responsiveness claims. Native focus loss, release,
document replacement and geometry changes must stop the timer/capture
and cancel the gesture according to the consumer contract.

## Qualification

```sh
make BUILD=build/bidi-shape test-bidi-viewer
```

The existing CI command now exercises eight viewer groups instead of
five. Three new focused groups:

1. A reference exhaustive-scan oracle matches 1,760 vertical queries
   across 220 visual stops (two directions, four preferred X values)
   including wrapped RTL/LTR prose, literal tabs/blank lines and
   uneven/empty GFM table cells. Check stop coordinate ordering,
   edge behavior and invalid arguments.
2. Preferred X 10,548/64 document pixels restored after traversing
   short and blank code lines to the next long paragraph. Shift
   extension and reversal, failed/cancelled reflow keeps the goal,
   successful width reflow and horizontal step reset it. Empty document
   and invalid direction are safe.
3. Both LTR and bidi modes complete 30 bounded diagonal/reverse drag
   ticks; both copy 172 original logical bytes at the end, including
   literal tabs and text after a horizontally overflowing code block.
   Check one-pixel overshoot, 48-px cap, extreme pointer input, saturation,
   reverse collapse, cancellation/release, manual-scroll cancellation,
   code-button exclusion, and no link activation/history push.

Full normal regression: **134 focused groups**, 91,707/91,707 Unicode
bidi character cases, 1,187/1,187 grapheme cases, 703/703 display inputs
(968 scopes); semantic oracle 691/703 + one crash-only + eleven known
differences, zero regression findings. Optional adapters and the new
tests pass ASan/UBSan locally with leak detection disabled; CI enables
it. Fresh default optional-bidi build passes the eight viewer groups.
All six previous bidi PNGs retain the same local hashes in normal and
sanitized runs.

## Remaining work

Native timer/capture/key/focus mapping, link traversal, actual clipboard
and opening authorized URLs/files, native DataTypes class and RastPort
transfer remain open. The subsequent [Unicode literal source-inspection
checkpoint](portable-unicode-literal.md) adds isolated RTL words and
visible control/missing-glyph labels; full effect-preserving UTS #55
source display remains a separate gate. Do not silently alter copied bytes. Other retained-page memory, performance,
bidi class/line-break and Cairo mutex/Pixman TLS native qualification
gates stay unchanged. See [native-next.md](native-next.md).
