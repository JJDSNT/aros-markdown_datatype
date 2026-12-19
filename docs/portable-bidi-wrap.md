# Bounded Unicode line fitting and wrapped-scope raster

> Checkpoint record. Limits, refusals, spacing and fitting have changed since:
> see [the page compositor as it is now](bidi-compositor.md).

Date: 2026-12-18. Optional host checkpoint for **one display scope**;
not the native DataType, full Markdown page or interactive viewer.

## Design

The [display projection](portable-display-paragraph.md) supplies an
immutable logical stream and its semantic ranges; libunibreak supplies
whole-display line opportunities and grapheme boundaries; SheenBidi
resolves the parent paragraph once. The
[directed line shaper](portable-bidi-shape.md) shapes the proposed
physical range using its L1/L2 visual ordering and line-local context.
HarfBuzz returns exact glyph advances and logical cluster mappings.
No new dependency or changes to the default core/page/viewer profile.

`amdt_bidi_wrap_build` fits a scope from an existing
`amdt_bidi_shape_analysis` and a stable font portfolio. The result owns
committed shaped lines so later drawing need not remeasure. Its fonts
and face cookies remain borrowed. It is independent of the analysis
lifetime but semantic mapping still requires the original display.
All geometry is in 26.6 px. No per-instance global cache.

### Fit, break and reshape policy

- Use only UAX #14 opportunities intersected with UAX #29 grapheme
  boundaries, and the end of each actual line segment. Do not invent
  breaks at links, emphasis, script or semantic leaf boundaries.
  Suppress soft opportunities inside contiguous literal inline-code
  runs; a long word or code unit with no legal break explicitly
  overflows rather than being cut to arbitrary bytes. Fenced code is
  outside the projection and continues to use the previous renderer.
- Starting at the current logical offset, shape successive legal
  candidate endpoints in order, using the **same complete paragraph**
  analysis and the exact physical-line context of that candidate.
  Keep the last fitting candidate when the first measured overflow is
  reached. If the first indivisible candidate overflows, commit that
  whole unit and progress. Do not assume width is monotonic across
  contextual changes, and do not claim globally longest/optimal fit:
  a later endpoint might fit after the first overflow. This bounded
  conservative greedy policy prioritizes correctness of committed
  geometry over typography optimization.
- A single collapsed ASCII prose gap at a chosen internal soft wrap
  may be undrawn (only when removing it keeps an EGC boundary and
  does not make the visible range empty). Literal/non-ASCII spaces
  are not trimmed. The **consumed logical length** retains the gap;
  `visible_length` is the independently shaped prefix. Every display
  byte is consumed exactly once, including separators. A logical copy
  never obtains its text from reordered/rejoined visual lines.
- Distinguish mandatory Unicode physical line separators from UAX #9
  paragraph separators. SheenBidi P1 resets base direction across its
  B separators; an internal U+2028 (or another UAX #14 mandatory
  separator) ends a physical line **without** resolving a new
  paragraph. CR/LF, NEL and the mandatory separators are recognized;
  provider paragraph separator ranges are excluded from shaping.
  Blank mandatory lines have regular-face metrics and no glyphs.
  Terminal separator consumes the final line, no synthetic extra
  empty line; completely empty projection has zero lines. The
  libunibreak final byte can carry HARD even for an ordinary letter
  (synthetic end). The header contract is corrected to distinguish
  this from an actual separator; no change to existing flag values.
- Each line records its paragraph index/base level, logical offset/
  consumed length, visible length, soft/hard/paragraph-end/overflow/
  empty flags, y/width/ascent/descent and its shaped visual item plan.
  UAX #9 format-control rejection is still paragraph-wide and is now
  cached **once per analysis**, instead of scanning the whole paragraph
  again for every fit probe. Existing restricted script/font/format
  policy remains in force. The original single-line shaping API is
  unchanged for consumers.

### Bounded work and failure

- Limits for a single analyzed scope: existing 64 KiB / 1,024 bidi
  paragraphs. Reflow options have hard ceilings of 2,048 committed
  lines, 8,192 exact probes, 4 MiB of candidate input bytes, 16,384
  retained items and 262,144 retained glyphs. Existing per-line
  provider caps also apply. Geometry accumulation is overflow-checked;
  output is all-or-nothing. User options can lower limits, not raise
  them. No automatic partial layout.
- Cooperative cancellation checked during policy scan, paragraph
  fitting, before and after probes and on append. The provider itself
  is synchronous. Prior candidates freed as soon as superseded;
  per-scope lines and glyphs freed on error. Exact probes may repeat
  some work; the byte budget counts candidate input bytes, **not**
  actual provider operations/heap or guaranteed wall-clock time.
  Very wide or unusually complex scopes can exhaust a budget despite
  being valid Markdown. Native profiling, allocator injection and
  work scheduling are still necessary, especially on m68k.
- No emergency arbitrary EGC wrapping for overlong words. No
  hyphenation, justification, BiDi isolate/override display or emoji
  ZWJ/color support, shaping across semantic items with different
  fonts, or full UAX #14 class corpus claim. Language/Unicode
  tailoring and security presentation remain separate gates.

### Cairo proof

`amdt_cairo_render_bidi_scope` uses the existing optional Cairo
font portfolio and line drawing routine, fits all lines of the scope
at the requested viewport width (content inset min(12,width/4)),
and renders to a clipped white ARGB32 image. Fitting RTL-base lines
right-align and LTR-base lines left-align; overflows are left anchored
and clipped in this proof, not an implemented horizontal scrollbar.
Gap defaults to 4 pixels; natural height/width, line and overflow
counts are returned in diagnostics. This is not yet the document
renderer: no block spacing, nesting, tables, fenced code headers,
scrolling, visual caret/hit testing or link activation. Target
paragraph alignment and visual interaction policies can still change.

## Evidence

```sh
make deps
make unicode-deps
make bidi-deps
make BUILD=build/bidi-shape test-bidi-wrap
```

Seven focused groups, normal and ASan/UBSan:

1. Exact width fit, gap consumed but undrawn, width-minus-one overflow.
2. Mixed Hebrew/Arabic/Latin/numbers, **1 → 4 lines** at 600 → 100 px;
   RTL base persists across all lines and 44 logical bytes copied in
   original order. Both layouts remain independently valid.
3. CJK punctuation around a linked character, indivisible overflow;
   cross-style combining accent remains one glyph/EGC; inline code
   with internal spaces and NBSP preserved without illegal breaks.
4. U+2028 internal physical separators (including empty line) retain
   base RTL; structural Markdown hard break starts a new LTR paragraph;
   explicit terminal separator and empty projection covered.
5. Lowered probe, byte, line, item and glyph limits; cancellation,
   bad arguments and restricted format control fail atomically.
6. 1,000-word scope (3,999 display bytes): **334 lines, 1,333 probes,
   11,991 measured candidate input bytes** at 100 px. These are
   deterministic counts with this local font, not a native benchmark.
7. Real Cairo mixed-direction scope: **3 → 7 lines** at 640 → 225 px,
   719 blue link pixels in the 225 × 240 image, same raster on
   repeated rendering; normal/sanitized PNG same SHA-256
   `5471b64e75d3ddc71fbfc6e979d3191df3d3ecfd871b84ab9bacb3443bd71873`.
   CI publishes `markdown-bidi-wrap-preview`. Pixel counts are local
   evidence, not cross-platform golden hashes.

The focused validation checks exact uninterrupted logical byte coverage
and legal soft breaks, base level, committed shape geometry, item
coverage and independent fresh glyph/cluster equality for final line
ranges. Reflow does not use a guessed sum of pre-shaped word widths.

Regression evidence: all **96 existing normal portable/optional
groups** plus seven directed-line groups pass; new seven wrap groups
pass. Unicode BidiCharacterTest **91,707/91,707** and grapheme tests
**1,187/1,187** pass, Markdown display differential 703/703 inputs
(968 scopes), semantic oracle remains 691/703 with one crash-only
and 11 known differences, zero new regressions. Host HB/Cairo,
Unicode and bidi corpus also pass ASan/UBSan. Local leak checking
disabled as in earlier host runs; CI retains it. Previous checkpoint
CI succeeded. Existing Latin demo and previous single bidi line
remain byte-identical (SHA-256 respectively
`0bea233abea4308c042a777c960b1175e6e7898e25875265b0d79483371082a5`,
`b0e19866cb980419ae3341040186161654acfd409360d3349f1e8b7bd1057497`).

## Next gates

1. The [bidirectional geometry checkpoint](portable-bidi-geometry.md)
   implements visual cluster geometry over committed line plans, dual
   caret affinity, grapheme/ligature handling, logical consumed gaps,
   discontiguous selection, exact link hits, visual traversal and
   logical copy within one scope. Six focused host groups pass.
2. Wire real viewer gestures/keyboard, click-versus-drag cancellation,
   navigation, scrolling and cross-scope selection; retain the committed
   logical range/affinity across reflow.
3. Integrate scope layout into whole Markdown document pages, tables,
   lists, code, independent overflow and scrolling while preserving
   previous reference renderer/pixels. Complete provider class-based
   BidiTest and full line-break corpus, robust allocation/latency/font
   discovery and native x86-64/big-endian m68k acceptance.
4. Existing Cairo mutex/Pixman TLS, native DataTypes/clipboard/openers
   gates remain independent and open.

No changes to upstream SheenBidi, Cairo, Pixman, AROS SDK or other
repositories.
