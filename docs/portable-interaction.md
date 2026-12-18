# Portable interaction — selection, copy and syntax coloring

> Later checkpoint: [logical paragraph display projection](portable-display-paragraph.md)
> adds a width-independent semantic/display map and optional whole-scope
> grapheme analysis. Visual bidi, cross-style shaping and rendering
> integration remain open. The evidence below describes this checkpoint.

Date: 2026-12-18. Advances R2/R3/R5 portable portions on top of the
[code checkpoint](portable-code.md). Native acceptance remains open.

## Logical selection and copying

`amdt_selection.h` defines an internal, provisional document-bound range of
semantic leaf IDs and UTF-8 byte offsets. Endpoints are validated against
the immutable document, normalized (reverse drags work), half-open, and
independent of viewport width or scroll. Soft/hard breaks have virtual
offsets 0 and 1. Arbitrary callers must pass scalar boundaries; visual
carets use the finer policy below. Do not use the range after document
disposal or reuse it with a different document.

`amdt_selection_copy` extracts plain UTF-8 text in semantic document order:
- Markup delimiters, link URLs, image URLs, list markers and generated
  decorations are not copied; link labels and image alt text are.
- ASCII prose whitespace and soft breaks collapse to spaces; hard breaks
  and block transitions emit newlines. Selection at explicit whitespace
  edges may retain a collapsed space; a visual wrap does not insert a newline.
- Table cells use tabs within a selected row and newlines between rows,
  including intervening empty cells. This is a logical range, not a
  rectangular table selection or a formatted spreadsheet export.
- Code bytes (including tabs, newlines and parser-normalized indentation)
  are preserved. `amdt_code_copy` accepts a code block ID and extracts the
  complete semantic contents, including any terminal newline, without
  the fences or language identifier. Empty blocks work. This is distinct
  from exporting exact source Markdown, whose mapping has not been built.
- Query required length first, then fill a caller-owned, disjoint buffer
  with one extra byte for NUL; insufficient capacity writes nothing.
  No clipboard device, allocation or platform runtime is needed.

## Visual interaction

`amdt_cairo_caret_at` converts viewport pixels plus scroll to logical coordinates,
finds the nearest nonempty line and nearest fragment, and snaps to the
nearest HarfBuzz cluster advance boundary. A ligature or combining sequence
is indivisible. Tabs/collapsed spaces are indivisible. Exotic nonmonotonic
advance cases fall back to measured fragment boundaries. Blank lines and
gaps snap to neighboring content, and an entirely empty document has no
caret. This initial profile is horizontal LTR, with a linear nearest-line
and nearest-fragment search; optimize/cull/cache for interactive native use.

`amdt_cairo_render_ex` highlights a validated logical range with light blue
advance-box backgrounds behind glyphs. The same range works after reflow.
Geometry is cluster-based rather than glyph-ink-based; arbitrary scalar
endpoints passed programmatically may highlight the entire intersected
cluster. Selection of newlines, blank lines, margins and generated markers
has no standalone visual rectangle. Tables use logical document order
even if the visual band order differs. The original render function
delegates to the extended renderer with no selection.

## Syntax highlighting

The dependency-free lexical classifier recognizes aliases for C/C++, Java,
JavaScript/TypeScript, Python and JSON; identifiers are ASCII
case-insensitive for language lookup. It classifies keywords, strings,
numbers, comments and C directives. Includes multiline C-family comments
and Python triple-quoted strings. Unknown/omitted language identifiers
remain uncolored, and inline code is not syntax-colored. This is not a
full language parser: template interpolation, raw strings, regex literals,
embedded languages, preprocessor continuations and complex grammars are
not comprehensively supported.

Cairo builds a per-code-leaf byte-class map once per page (combined pointer
table plus classifications bounded to 16 MiB) and colors the already-shaped
glyphs by their cluster start without changing glyph positions or wrapping.
The render option can disable coloring; the original entry point enables
it by default. No code is executed or external grammars/resources loaded.
The default core remains independent of Cairo, HarfBuzz and extra libraries.

## Native integration and acceptance (open)

When the AROS SDK/hosted targets are available:
1. Connect pointer drag and scrolling to the [portable viewer controller](portable-viewer.md),
   then bind native keyboard selection and Select All to the DataTypes/MultiView
   object's semantic range. Qualify empty documents,
   blank lines, long code blocks, links and nested tables. Define caret and
   visual selection policy for bidi, fallback fonts and full Unicode.
2. Bind the normal Copy command to the selected UTF-8 text exporter, and
   bind the rendered Copy code button and semantic action intent from the
   [navigation checkpoint](portable-navigation.md) (also support existing
   consumer/menu conventions; do not assume control of every viewer toolbar). Qualify actual AROS clipboard encoding/interoperability,
   negative/absent clipboard paths and ownership/lifetime.
3. Qualify color theme/customization, accessibility, and an on/off control.
   Keep language highlighting optional, support unknown languages without
   a hard dependency on grammar packages.
4. Exercise the class on hosted x86-64 and big-endian m68k: reverse drags,
   clipboard round trips with Portuguese/Unicode, tabs, reflow and table
   order, multiple objects, OOM/cancel and disposal.
   The Cairo mutex and Pixman task-local-storage gates remain independent.

## Evidence

Linux x86-64 host:
- `make test test-hb test-cairo render-demo`: 19 model, 18 layout,
  6 interaction, 6 shaping and 10 Cairo groups, **59 total**.
- Interaction groups cover reverse/empty/invalid selections, UTF-8 scalar
  boundaries, soft/hard breaks, cross-block selection, table empty cells,
  code copy, wrong document rejection, capacity negotiation, lexer profiles
  and truncated token bounds.
- Real-font test swept a caret across "office" without splitting its ffi
  ligature, and across a decomposed accented character without splitting
  its cluster. Selecting "café" yielded 5 UTF-8 bytes and 643 changed
  pixels; selection survived reflow and viewport crop matched exactly.
- Syntax test found 175 keyword, 140 string and 52 number-colored pixels;
  disabling syntax matched the unknown-language render byte-for-byte.
  Tests for both fence spellings, tabs, tables and existing scroll
  comparisons still pass.
- ASan/UBSan ran locally with leak checking disabled due to the recorded
  host restriction. CI retains leak checking.
- Historical fixture before the [conformance checkpoint](portable-conformance.md):
  `make render-demo` rendered the expanded 620x1102 fixture (40 lines,
  264 measured spans). SHA-256:
  `03fc00d8ed126585b74cf7d9e51f8f838fa4b1ed8debb710f16215bf448ae494`.
  A selected preview can be produced via:
  `build/amdt-render tests/fixtures/render.md selected.png 620 /usr/share/fonts/truetype/dejavu "ação, coração e informação."`.
  This host CLI's exact substring is a diagnostic only, not the native UI.
  Selected preview SHA-256:
  `76bfacc348572acf7c9b62800db8f542a0d4a4b5bcbbe75e1660048233e600c6`.

No native AROS binary or clipboard integration was produced; no native
gate has been marked accepted. No changes to upstream libraries required.
