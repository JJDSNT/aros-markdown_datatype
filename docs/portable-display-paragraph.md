# Logical paragraph display projection and cross-style Unicode boundaries

> Checkpoint record. Limits, refusals, spacing and fitting have changed since:
> see [the page compositor as it is now](bidi-compositor.md).

Date: 2026-12-18. Advances R2/R3/R5 after
[restricted mixed-script LTR shaping](portable-mixed-script.md).
Portable foundation only; the current Cairo renderer is unchanged.

## Why a separate logical display stream

The semantic tree preserves decoded content and markup structure, while
the existing layout walks its leaves independently. Width-dependent
visual fragments cannot be the input to paragraph-level Unicode analysis:
they may already omit whitespace at wraps or split a grapheme across
different styles. Conversely, raw Markdown source contains delimiters,
entities and link targets that do not belong to the visible text.

The [Unicode bidi algorithm](https://www.unicode.org/reports/tr9/)
resolves paragraph context before line-local reordering. The
[grapheme algorithm](https://www.unicode.org/reports/tr29/) works on
text sequences, not Markdown node boundaries. Therefore construct a
width-independent logical stream first; keep semantic identity and
formatting as metadata instead of inserting artificial characters.

## Dependency-free projection

`amdt_display_build` / `amdt_display_build_group` create an owned
immutable projection of one scope, borrowing the parsed document:

- Paragraph, heading, table cell/header (each cell is independent).
- Tight list items may omit paragraph nodes in MD4C. Enumerate their
  maximal contiguous groups of direct inline children via
  `amdt_display_next_group`, then build each group separately. Nested
  blocks, quotes and sublists never leak into the surrounding group,
  including when a literal code block separates two direct inline groups.
  The preorder model permits validation of group starts without
  rescanning all preceding siblings.
- Style runs retain heading level, emphasis, strong, strikethrough,
  literal/code style, semantic link and image-alt IDs. Link targets,
  raw Markdown syntax, list-marker decorations and actual images are
  excluded. HTML text remains inert. Fenced/indented code and HTML
  blocks are separate literal-layout policies, not these prose scopes.
- Collapse internal ASCII whitespace and semantic soft breaks to a
  single U+0020. Drop leading/trailing prose gaps and gaps around
  hard breaks, matching the current layout at wide width. Structural
  hard breaks emit LF with semantic virtual offsets 0..1. Retain inline
  code bytes including literal tabs and multiple spaces, and non-ASCII
  whitespace such as NBSP. No visual wrap gaps or line breaks inserted.
- Each run has a contiguous display byte range and a half-open semantic
  range; ordinary and literal text have exact byte mappings. A collapsed
  gap may cover multiple text leaves and soft-break nodes. Its style/link
  is that of the first whitespace, consistent with existing layout
  attribution; its logical interval includes the *entire* collapsed gap.
  This deliberately provides more information than the old fragment
  representation, which retains the first whitespace source.
- Use `amdt_display_to_semantic` and `amdt_display_from_semantic`
  for scalar-boundary conversion. Affinity (BEFORE/AFTER) disambiguates
  shared style/node boundaries and maps the interior of a collapsed
  whitespace interval to the chosen end. Omitted leading/trailing gaps
  map to the adjacent boundary. Empty projection has no display caret.
  Out-of-scope leaf, partial UTF-8 scalar, bad offset or affinity fail.
- `amdt_display_selection` maps a display range to semantic carets
  in document order. Nonempty start/end use AFTER/BEFORE respectively;
  empty ranges produce one consistent caret. This does not change the
  existing semantic-copy normalization policy; a selected interval may
  include omitted semantic whitespace inside it. Exact projected text
  is available from `amdt_display_text`. These are **not raw Markdown
  source offsets**, and they do not represent visually reordered text.

The projection is part of the portable C99 archive, no new external
dependencies and no changes to parsing, layout or rendering behavior.
Construction supports the existing custom allocator contract and
cooperative cancellation. Defaults and upper limits per scope: 64 KiB
display bytes, 16,384 runs, 8 MiB visited input bytes, 100,000 inline
nodes, depth 128. No partial result on failure; prior projections remain
valid. Text and run storage grow geometrically, not per-byte semantic
objects. Lookup uses binary search over ordered runs plus bounded ancestry
validation for semantic scope membership. Native peak-memory and
performance qualification remain pending; no global document cache.

## Optional whole-scope Unicode analysis

`amdt_display_unicode_build` borrows the projection, runs the existing
pinned libunibreak adapter over the complete displayed stream, and owns
a bounded per-display-byte flag map. No new dependency. This sees through
style/link transitions, unlike per-leaf analysis. The result is an
advisory grapheme/soft/hard opportunity map, **not a final line layout**:
literal inline code must retain its no-wrap policy and style-dependent
font shaping may prohibit otherwise legal breaks.

`amdt_display_unicode_snap` converts scalar-aligned display offsets
to a complete preceding/following grapheme boundary and semantic caret.
`amdt_display_unicode_selection` expands a nonempty range outward to
whole graphemes before mapping it to semantic selection (empty ranges
snap AFTER and stay empty). Hebrew or Arabic logical bytes are preserved
verbatim by the projection; this is not visual RTL support. The new
analysis and selection helpers are tested independently of the renderer.
They have not yet replaced the existing Cairo per-fragment caret,
selection geometry or shaping; cross-style visual grapheme composition
and bidi remain open.

## Evidence

```sh
make deps
make test
make conformance-deps test-conformance
make unicode-deps
make BUILD=build/unicode UNICODE_BREAKS=1 test-unicode test-itemize test-cairo
```

- Eight focused projection groups: multi-leaf whitespace including a
  soft break and linked labels; trim/hard-break policy; nested style,
  entities, inert HTML, alt and literal code; independent table cells;
  invalid scalar/scope checks; 11 injected allocation/resize failures,
  cancellation and lower configured limits; exact 64 KiB and 16,384-run
  bounds vs overflow; separated tight-list groups; layout differential.
  Every valid display scalar boundary round-trips with both affinities.
- The existing pinned conformance gate now additionally reconstructs
  every applicable scope and compares every emitted layout fragment at
  wide width (bytes, source semantic node/offset, style, hyperlink,
  image-alt, hard-break placement, coverage). **703/703 input examples
  and 968 scopes** match the actual layout: 728 CommonMark scopes,
  64 GFM 0.29 scopes, 176 GFM extension scopes. Separate from the
  existing semantic comparison with the upstream spec oracle; that
  remains 691/703 matches, one crash-only pass and 11 known differences
  (652/652 CommonMark), zero regressions. No silent coverage rebaseline.
- Five new whole-display Unicode groups: cross-style accent, emoji ZWJ,
  regional flag, Indic conjunct and Han variation selector are each one
  grapheme across semantic leaves. Snapping avoids their interior,
  including at link boundaries; expanded selection copies their exact
  bytes. CJK punctuation and Latin alphabet opportunities span link
  boundaries. Hard/soft breaks, empty/invalid input and logical Hebrew
  selection are covered. The 1,187-case Unicode 15.1 grapheme corpus
  remains fully passing.
- **96 focused groups** in the complete optional profile: 20 semantic,
  20 layout, 8 selection/action, 8 display projection, 6 shaping,
  5 Unicode boundaries, 5 whole-display Unicode, 5 script itemization,
  19 Cairo. Normal baseline/optional and ASan/UBSan passed (local leak
  checks disabled under prior host restriction; CI retains them).
  Original Latin demo remains byte-identical across all four builds,
  SHA-256 `0bea233abea4308c042a777c960b1175e6e7898e25875265b0d79483371082a5`.

## Next implementation gates

1. [Portable UAX #9 provider and byte mapping](portable-bidi.md) now
   implemented and passes all 91,707 character cases. Structural hard
   breaks split bidi paragraphs; complete class-based corpus, allocation
   failures, native memory/endian and production provider choice remain
   pending.
2. Integrate whole-scope line opportunities into font/style-aware
   itemization and reflow, preserving inline code and contextual shaping.
   Define a cross-style grapheme rendering policy before exposing visual
   carets based on the new analysis. Full line-break and bidi conformance
   suites are separate acceptance gates.
3. Reorder shaped runs per line, map visual carets with affinity and
   preserve logical copy; add differential pixel, selection and hit-test
   fixtures for mixed directions, neutrals and style boundaries.
4. Qualify native x86-64 and big-endian m68k, Unicode services, native
   bitmap/DataTypes bridge and independent Cairo/Pixman hardening gates.

No native acceptance claimed; no upstream library modifications.
