# Portable document viewer controller

Date: 2026-12-18. Advances the R2/R3/R4/R5 portable parts of the
[roadmap](research/0001-native-markdown-datatype.md), following the
[rendered navigation and copy controls](portable-navigation.md).

## Controller and ownership

`amdt_viewer.h` / `src/amdt_viewer.c` (the controller, `amdt_controller.h`,
which asks its page through the functions of `amdt_page.h`) and
`src/amdt_viewer_cairo.c` (the pages of Cairo) provide an optional, serialized
controller above the Cairo page, not a new OS library or BOOPSI class.
The constructor borrows an immutable parsed document and font portfolio,
owns one current Cairo page, and allocates no history entries dynamically.
The caller must dispose the controller before the document or fonts.
The dependency-free semantic core and standalone rendering APIs remain
unchanged; the optional Cairo test job builds/exercises the controller.

The controller manages viewport dimensions, natural scroll extents, both
scrollbars, the semantic selection, one active primary-pointer gesture
and bounded same-document anchor history. UI consumers obtain current
state and a bitmap, and feed coordinates in the same viewport pixel space.
The new Cairo outer-width accessor includes horizontal overflow and margins.
Offsets clamp to the actual scrollable extent and the renderer's limit.
A width change builds the next page before replacing the old one; a
height-only resize reuses it. Unchanged resize is a no-op. A failed resize
leaves the old page, dimensions, selection, scroll, history and pending
gesture untouched. Successful geometry change preserves the logical
selection, cancels pending clicks and re-resolves the current anchor.

## Input and action dispatch

- The drag threshold is four pixels on either axis, a provisional portable
  default. Once crossed, a gesture remains a drag even if the pointer
  returns to its origin. Release processes motion as well, so a lost move
  event cannot turn a drag into a link activation.
- Drag selection uses the existing cluster-snapped carets and logical
  UTF-8 range, including reverse drags. Outside drags clamp to the visible
  viewport on normal motion; the subsequent [drag-scroll checkpoint](portable-bidi-vertical-drag.md)
  adds an explicit selection-preserving scroll tick. A plain click on non-action content
  clears selection. Code controls are not selectable text; dragging a
  code control cancels its activation without altering the selection.
- Manual scroll changes, successful geometry changes, history navigation and
  explicit cancellation clear pending pointer activation. Native focus/
  input capture and lifecycle must call the cancel method as appropriate.
  Cancellation preserves the most recent selection; no I/O is performed.
- Pointer release or semantic-node activation returns an event. For a copy
  event, use the existing two-pass code exporter and native clipboard
  integration. For a link event, same-document anchors have already
  updated the local viewport; external/relative/blocked/missing targets
  are returned without changing history or starting I/O.
- Programmatic selection and rendering reuse the same semantic range.
  The caller may query/fill plain selection bytes or set a validated
  range for later menu/keyboard binding. The returned pointers/action
  data are borrowed; don't retain across disposal or document replacement.

## History semantics

History contains up to 32 locations per view, including the current
location. Internal link jumps record a heading ID (root ID for `#`);
the controller restores that heading against the current layout after
reflow. Repeating the same current destination at its current scroll
position does not add another entry. New navigation from the middle
drops the forward branch and a full history evicts the oldest entry.
An explicit vertical scroll switches the current location to a pixel
snapshot, clamped on restore; it does not add a history entry per wheel
event. Anchor jumps reset horizontal offset to zero; manual horizontal
scroll is stored with the location. Distinct anchor IDs remain distinct
even when vertical clamping places them at the same offset.

Back/forward is **intra-document only**. No parser rerun, document loader,
filesystem operations, cross-document history, clipboard write or
external launch is involved. No assumption is made that MultiView has a
particular toolbar or that a DataType may independently replace a loaded
object. See the [remaining-work and qualification checklist](native-next.md).

## Tests

Linux x86-64 host Cairo test groups now include real-font end-to-end
sequences through the viewer API: pressed link dragged and released,
return to origin, release-only motion, cancel, height-only resize,
failed resize, internal navigation, back/forward, semantic selection
retained on reflow, exact copy bytes, true rendered viewport comparison,
four external/relative/blocked/missing target outcomes, code button
click/drag, extreme pointer coordinates, scroll cancellation, independent
empty document/second view, cross-document selection rejection, horizontal
overflow clamp, duplicate destination, branch truncation and bounded
history eviction. The destination moved from 100 px to 249 px after
reflow. The history kept 31 back/forward steps plus the current entry.

The combined suite comprises 20 semantic, 19 layout, 8 interaction,
6 real-font shaping and 14 Cairo groups (67 total). The existing 703-case
conformance corpus is unchanged (691 matched, 1 crash-only passed,
11 known differences, no regressions). Normal and ASan/UBSan tests passed
locally (local leak checks remain disabled due to the recorded host
restriction, CI keeps them enabled). The demo fixture is 620x1293,
47 lines and 282 shaped spans; regular and sanitized PNG SHA-256 match:
`db80f3a66e5256dd9b82a86df5c7b32ea5597a205c2ae3f6415ffc504d629b50`.
These are serialized host proofs;
neither native event delivery, clipboard, safe file opening nor rich
renderer concurrency is accepted.

The [viewport and Unicode checkpoint](portable-viewport-unicode.md) adds
per-page vertical indexing during viewer preparation/reflow, with full
reference fallback, and explicit optional fallback faces. Earlier group
counts and demo hashes above are historical.
