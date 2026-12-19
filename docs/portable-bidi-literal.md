# Literal blocks in the portable bidirectional page

> Checkpoint record. Limits, refusals, spacing and fitting have changed since:
> see [the page compositor as it is now](bidi-compositor.md).

Checkpoint: 2026-12-18. Extends the [experimental document
compositor](portable-bidi-page.md), which originally rejected code and
HTML blocks. It now composes both using the existing restricted LTR
literal rendering contract. The subsequent [source-inspection profile](portable-unicode-literal.md)
adds RTL islands and visible control/missing-grapheme labels. No change to the default page/viewer, OS
interfaces, upstream libraries, SDK or accepted native gates.

## Shared layout and raster

- `amdt_layout_build_literal` builds one code/HTML subtree at local
  origin in the original immutable document. It uses the same builder,
  font measurement, literal tab advance, structural line breaks,
  code-header and overflow rules as `amdt_layout_build`. Original node
  IDs remain valid for selection, copy and action routing. No cloned
  document, generated Markdown or second parse.
- The optional bidi compositor keeps a literal entry with its shared
  layout and syntax classes, alongside retained bidirectional prose
  entries. `amdt_bidi_page_box.literal` distinguishes a literal entry
  (its display/geometry pointers are NULL). Reuse the existing
  `draw_line` path, translated to the entry origin, rather than
  reimplementing a code header, icon, lexer, selection background or
  glyph colors. Literal entries retain layout and caret stops; the
  existing draw path still reshapes fragments at paint time.
- Backtick and tilde fences, recognized language labels, empty code
  and indented literal blocks use the shared rules. Code retains
  horizontal overflow, never wraps a code line just to fit a viewport.
  The copy button header remains bound to its layout rectangle and
  scrolls with the document. Actual copy intent is identified through
  `amdt_action_at`, then `amdt_action_copy_code` returns the whole
  semantic code bytes, including terminal newline and internal tabs.
  Leading indentation tabs may be expanded by the Markdown parser;
  this is semantic code copy, not raw file extraction.
- Syntax cache is scoped to relevant original nodes rather than
  allocating a document-wide pointer array for every literal.
  Existing whole-page syntax caching and default syntax-on behavior
  remain unchanged. `amdt_cairo_bidi_page_render_ex` adds a syntax
  switch; original page render wrapper keeps syntax enabled. No
  evaluation of code. HTML is drawn and copied as inert text; no
  element interpretation, script execution, link activation or fetch.
- Build literal stops using the existing measured fragment/cluster
  geometry (tab: one indivisible blank advance; combining sequence
  or ligature: indivisible shaped cluster). Verify sequential visible
  semantic byte coverage against the parser's one coalesced text
  leaf for a nonempty literal block; reject an unexpected model rather
  than omit text. Newline bytes do not have independent highlight
  ink; keep logical terminal and blank-line stops, including both
  sides of a physical line boundary. CRLF, if present, is atomic.
  Empty code has no text caret but retains the copy control.
- `amdt_cairo_bidi_page_semantic` and
  `amdt_cairo_bidi_page_find_semantic` expose exact original node/byte
  boundary plus affinity for prose and literal positions. Match
  represented cluster endpoints only; do not guess a ligature
  interior or omitted collapsed whitespace. Stop IDs remain
  page-local. Hit testing selects the nearest literal line and stop
  using retained geometry; literal caret painting and selection reuse
  Cairo layout. Cross-entry selection normalizes original semantic
  endpoints, preserving code whitespace and the existing block
  separator policy.
- New aggregate limits: 2 MiB literal semantic text and 100,000 literal
  fragments, lowerable with page options. Cumulative line/glyph budgets
  include literal entries; each literal stop allocation is bounded by
  glyph/fragment/line endpoints. Cancellation is propagated through
  the layout and stop-building loops. The existing bounded lexer
  does not poll individually within a leaf. No per-block full-doc
  scan for syntax classification. On failure no partially built page
  is published. Serialized Cairo and borrowed document/fonts remain
  the contract.

## Verification

Run after fetching pinned parser/Unicode/bidi dependencies and installing
host HarfBuzz, Cairo, FreeType and the documented fonts:

```sh
make BUILD=build/bidi-shape test-bidi-literal
```

Five new focused integration groups (normal and ASan/UBSan):

1. Both fence forms produce identical full page raster; a 230 px
   requested page expands to 630 px for a long code line. 630×96 exact
   pixels against existing literal renderer; one internal tab, 86
   exact copied bytes. Header copy actions tested after scroll, drag
   cancellation, empty block, and a 5 px narrow viewport.
2. A 20-byte code body with internal tab, blank line, combining
   accent and terminal newline has exact whole-selection copy and
   stable semantic endpoints across width changes. Hit both tab
   edges and blank line; no caret inside the combining cluster.
   2,551 changed selection pixels and 38 changed caret pixels confined
   to the code body. Cross-entry selection from Latin/Hebrew prose
   through literal code to Arabic/Latin prose preserves literal bytes.
3. HTML including a literal href is visible/copyable but generates
   no link action; 402×68 exact pixels against existing inert HTML
   renderer.
4. A mixed page with prose, two highlighted code blocks (one nested
   in a quote), table links, inert HTML and a heading has three
   literal blocks/77 semantic bytes/four literal fragments.
   Syntax toggle changes 826 pixels confined to code bodies.
   Repeated raster and cropped scrolled viewport are exact locally.
5. Aggregate byte/fragment/glyph limits, cancellation after partial
   work failed atomically; the initial RTL rejection case is historical
   and now succeeds in the [Unicode literal checkpoint](portable-unicode-literal.md).
   Existing page groups remain green with their updated acceptance policy.

Normal and sanitized `markdown-bidi-literal.png` SHA-256:
`20fdb17a10a18b639a52f5b1859204458a4f1d7c7999602394cc5736f55ab487`.
CI uploads `markdown-bidi-literal-preview`. Pixel counts and hashes
are local evidence, not cross-platform golden requirements.

Regression: **126** focused normal groups (121 prior + five new),
91,707/91,707 Unicode bidi character cases, 1,187/1,187 grapheme cases,
703/703 display input differentials (968 scopes); semantic oracle
691/703 + one crash-only + eleven known differences, zero regressions.
Optional host/bidi tests also pass ASan/UBSan. Local leak detection
disabled as before; CI enables it. Existing Latin demo and the four
bidi line/wrap/selection/page images retain their exact local hashes.
Previous document compositor checkpoint CI passed.

## Remaining gates

- The subsequent [bidirectional portable viewer checkpoint](portable-bidi-viewer.md)
  wires the composed page into the shared per-instance controller:
  pointer gestures, selection, visual horizontal traversal, Select All,
  scroll/reflow, internal anchor Back/Forward and syntax switch. Actual
  focus and OS bindings remain open. The following [vertical navigation
  and drag-scroll checkpoint](portable-bidi-vertical-drag.md) covers the
  portable up/down and explicit scroll-tick primitives.
- The [Unicode literal source-inspection profile](portable-unicode-literal.md)
  replaces the initial restricted LTR rejection with isolated RTL words,
  explicit fallback and visible control/missing-grapheme labels. The full
  language-aware, effect-preserving UTS #55 mode remains open. Whole-block
  copy uses original semantic bytes; raw Markdown export remains separate.
- Measure memory and large-document viewport traversal; retained
  literal glyph plans or a bounded cache may be an optimization,
  not a prerequisite for correctness. Complete Unicode class/line
  corpora, provider and font qualification, native hosted x86-64
  and big-endian m68k. Actual clipboard, openers, picture handling,
  Cairo mutex/Pixman TLS and native DataTypes/RastPort gates remain
  independent and open.
