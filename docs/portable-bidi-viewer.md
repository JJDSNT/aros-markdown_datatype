# Bidirectional portable viewer controller

Checkpoint: 2026-12-18. Extends the experimental retained document
compositor and literal-block checkpoint. This is host-side implementation
and evidence, not a native AROS DataType or public AROS ABI. The default
portable core and existing restricted LTR viewer build stay independent
of the optional bidi dependencies.

## Shared controller contract

- Compile `src/amdt_viewer_cairo.c` with `AMDT_WITH_BIDI_SHAPING=1` to include
  the optional backend, linked with the bidi page and shaper. Use
  `amdt_viewer_create_bidi` (see `include/amdt_viewer_bidi.h`) instead
  of the original constructor. Both modes can coexist in the same
  optional build, with independent per-document state. The document,
  fonts and optional cancellation context are borrowed; the viewer owns
  its page. Serialized use only. Page accessor returns NULL for the
  other mode; borrowed page/position is invalidated by width reflow.
- The original pointer down/move/up/cancel, scroll, back/forward,
  selection, activation and render APIs apply to both profiles. Use the
  shared four-pixel drag threshold. A press on text or link can select;
  a drag never activates a link; pressing a code button never selects.
  Release without a matching, uncancelled press emits no action.
- Internal anchor activation updates the viewport and bounded 32-entry
  history. External/relative/blocked/missing navigation and copy-code
  are semantic intents only; no external URL or clipboard is touched.
  Manual scroll clamps both axes and cancels pending pointer movement.
- Width resize builds the entire replacement first. If a build fails
  or is cancelled, the old page, current selection, gesture, scroll
  and history are preserved. Successful reflow restores logical
  selection and exact represented semantic caret/affinity (if absent,
  hide the visual caret). Logical shift anchor is remapped by affinity
  too when represented. Height-only resize reuses the page. History
  anchor locations are resolved against current geometry.
- New page traversal APIs expose visual edge, adjacent stop and caret
  rectangle. The sequence is scope order, physical line order,
  left-to-right within the line; includes literal code/HTML and table
  cells, skips scopes without stops. Distinct positions for the same
  logical offset are retained. Select All uses logical endpoints,
  not visual RTL edges. Decorations are excluded.
- `amdt_viewer_bidi_caret_set/get`, `amdt_viewer_bidi_step` and
  `amdt_viewer_bidi_select_all` expose portable keyboard primitives.
  Direction ±1 moves through the visual sequence with optional logical
  selection extension from an anchor. At an end, movement is a no-op;
  from an absent caret it chooses the corresponding visual edge.
  Caret movement reveals it using clamped scroll, no added history.
  Programmatic logical selection clears visual affinity. Actual key mapping and focus remain open. The subsequent [vertical
  navigation and drag-scroll checkpoint](portable-bidi-vertical-drag.md)
  adds preferred-X navigation and explicit host-timer drag-scroll primitives.
- Rendering combines current scroll, logical selection, visual caret
  and optional syntax colors in the same viewport. No global controller
  or document cache and no dependency on other AROS application projects.

## Host qualification

Run the existing pinned dependency preparation, then:

```sh
make deps unicode-deps bidi-deps
make BUILD=build/bidi-shape test-bidi-viewer
```

Five new test groups:

1. Mixed-direction link pointer activation, drag threshold, release
   and cancellation, code button intent and original tab/newline
   extraction, navigation classification and per-instance isolation.
2. Reverse drag across prose and literal code: 19 exact logical bytes;
   width reflow preserves selection, caret semantic endpoint and affinity.
   Viewport rendering matches the direct page renderer pixel-for-pixel.
3. Injected cancellation during replacement build preserves pending
   click and old page. Reflowed anchor Y: 115 to 206 px; 31 backward
   and forward transitions, bounded history and forward truncation.
4. 20 retained visual stops traversed in both directions across RTL
   prose and literal code; selection extension collapses on reversal;
   Select All returns 26 logical UTF-8 bytes. Caret reveal does not
   push history. Empty documents safely reject text traversal.
5. Original and bidi controller modes coexist; original accessor
   and render behavior retained.

Full normal regression: **131 focused groups**, 91,707/91,707 Unicode
bidi character cases, 1,187/1,187 grapheme cases and 703/703 display
inputs (968 scopes); semantic oracle 691/703 + one crash-only + eleven
known differences, zero regressions. Optional adapters pass ASan/UBSan
locally (leak detection disabled in this host environment; CI enables
it), with unchanged previous bidi image hashes. The new viewer PNG
(normal and sanitized) SHA-256:

```
a60262f1c8fb4afee2d9cdd003d27b87d51560eeaa8db32abbc59c84b12ea50c
```

CI runs the same new group and uploads `markdown-bidi-viewer-preview`.
Pixel counts/hashes are evidence for this host/font configuration,
not a cross-architecture baseline. The preceding literal checkpoint's
GitHub Actions run succeeded.

## Still open

- Native DataTypes/BOOPSI class, RastPort transfer, native focus,
  pointer capture, menu/clipboard (including Unicode/IFF ownership),
  external/local link dispatch authorization, cross-document history.
- Native key/timer integration for vertical and preferred-X movement and
  drag scrolling (portable primitives now implemented), focus order/link
  traversal and native selection feedback.
- The [Unicode literal source-inspection profile](portable-unicode-literal.md)
  adds local RTL shaping and visible labels. Full language-aware and
  effect-preserving UTS #55 ordering, inline code, bidi class/line-break
  corpora, font discovery/color emoji, memory/performance and allocation-
  failure qualification remain open.
- Independent native Cairo mutex and Pixman TLS/backend qualification
  and x86-64/m68k tests remain open. No changes to upstream graphics
  libraries; preserve the serialized fallback until proven safe.

See [native acceptance checklist](native-next.md).
