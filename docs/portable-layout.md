# Portable layout — headless reflow checkpoint

> Later checkpoint: [logical paragraph display projection](portable-display-paragraph.md)
> adds a width-independent semantic/display map and optional whole-scope
> grapheme analysis. Visual bidi, cross-style shaping and rendering
> integration remain open. The evidence below describes this checkpoint.

> Later checkpoint: [optional mixed-script LTR shaping and reflow](portable-mixed-script.md)
> extends the restricted profile within one semantic span. The evidence
> and limitations below describe this original checkpoint; paragraph-wide
> itemization, bidi and native acceptance remain open.

Date: 2026-12-18. This builds on the [semantic core](portable-core.md).
It advances the portable portions of R2/R3/R5, not native acceptance.
No Cairo, Pixman, AROS, font-system or browser calls are made here.

## Contract and use

`include/amdt_layout.h` defines a provisional internal C99 interface.
The layout contains ordered lines with logical advance boxes and per-unit
fragments referencing immutable semantic-node IDs and UTF-8 byte offsets
within node text. The original document must outlive all its layouts.
Multiple widths can coexist; changing width never reparses the document.

The caller supplies a deterministic measurement function. It receives a
UTF-8 span and style (heading level, bold, italic, code, strike, links,
image alternative or inert HTML), and returns how many bytes form its
first indivisible unit, its advance, ascent and descent. The layout checks
nonzero consumption, bounds and UTF-8 scalar boundaries. It does not
invent character widths or guarantee that the provider returns a complete
Unicode grapheme. The test provider is deliberately synthetic: for one
specific combining-mark fixture it returns a multi-scalar unit, proving
that an indivisible unit remains intact during reflow.

Coordinates are nonnegative integer backend units. The viewport width,
indent, inter-block gap, minimum line metrics and resource limits are
configurable. The layout uses measured advances, not the number of bytes.

```c
/* doc is a previously parsed amdt_document. measure is a caller function. */
amdt_layout_options opts;
amdt_layout *layout = NULL;
amdt_layout_options_init(&opts);
opts.width = 320;
opts.measure = measure;
opts.measure_context = font_context;
if (amdt_layout_build(doc, &opts, &layout) == AMDT_OK) {
    /* Inspect amdt_layout_line(), amdt_layout_fragment(), and node text. */
    amdt_layout_free(layout);
}
```

Reflow groups words across inline style boundaries and collapses ASCII
prose whitespace into a synthetic space. Soft breaks are space
opportunities, hard breaks terminate a line, and leading/trailing
collapsed whitespace is omitted. Overlong words break only at provider
unit boundaries. A single wider-than-viewport unit is emitted with an
overflow flag; even width one completes. No byte is cut inside a UTF-8 scalar.
Code blocks preserve literal spaces, tabs and newlines. The later
[code checkpoint](portable-code.md) supersedes the original tab policy
and wrapping: measured tab stops and horizontally overflowing code lines
are supported. Inline code preserves spaces within its leaf. Raw HTML is
still inert literal text, never interpreted.

The layout carries heading metrics, block identity, quote depth and
indentation, list item IDs (including task state through the semantic node)
and ordered-list ordinals on the first line. Continuations retain the indent.
It does not draw bullets, quote bars, rules, checkboxes or images. Image alt
text is laid out, and links/images retain semantic IDs; no resource is opened.
At this initial checkpoint table cells were emitted in row order as separate
linear blocks. The [table checkpoint](portable-tables.md) supersedes that
fallback with real column widths, wrap, alignment and cell boxes. The marker
area and tight/loose spacing remain renderer/layout refinements.

`amdt_layout_hit()` maps a logical coordinate into a fragment's advance box
with binary searches over lines and fragments. It uses the full line height,
not glyph ink; spaces are hit-testable, zero-advance fragments are not.
The ID/offset map is to semantic text only. As explained in the parser
checkpoint, a complete mapping back to original source byte ranges is not
available, and this is not itself a selection/caret or URL activation API.
The [interaction checkpoint](portable-interaction.md) adds logical ranges
and Cairo cluster-boundary caret positioning above this geometry.

## Robustness and resource model

- Custom allocator for all layout and temporary allocations; transactional
  result, leaving previous layouts intact on cancel/failure.
- Default caps: 200,000 lines, 500,000 fragments, 0x3fffffff maximum coordinate,
  and a deliberate traversal depth cap of 128. A temporary word buffer is
  separately bounded by the fragment limit; peak memory includes both
  buffer and output arrays. Defaults are provisional; measure m68k memory
  and stack requirements before native adoption.
- Checked coordinate arithmetic including line metrics, indent saturation,
  bounds and overflows. Cancellation polled at document traversal, unit
  measurement, fragment emission, long-span scans and line completion;
  cannot preempt a stalled provider.
- No shared mutable layout cache or global font state. Concurrent execution
  of separately owned layouts still depends on the selected allocator,
  measurement backend, and AROS runtime qualification.

## Evidence

`make test` now includes the layout tests (also in `make sanitize` and the
existing GitHub Actions workflow). Linux x86-64, GCC C99, warnings-as-errors:

- 17 existing semantic/robustness groups plus 12 new layout groups passed.
- Variable-width wrapping, width-only reflow without modifying the parsed
  document, cross-style words, heading metrics, soft/hard breaks, inert HTML,
  literal code, nested/ordered/task lists, linear table fallback, links and
  image alternatives, synthetic combining cluster and four-byte UTF-8 scalar,
  empty content, one-unit-wide viewport, advance-box hit-test and zero advance.
- Invalid provider results, cancellation, geometry/fragment/line/depth
  limits and 11 allocation failure points with no outstanding layout
  allocations. A 20,000-byte long word yields 10,000 lines at width seven;
  300 deterministic ASCII fixtures are laid out twice at varying widths.
- Local ASan/UBSan passed with leak detection disabled due to the previously
  recorded host restriction. CI retains leak detection; the preceding core
  commit passed that workflow, new layout CI is separate evidence.

## Remaining work

This is a logical left-to-right layout proof, not full Unicode typography:
no UAX #14 break opportunities or non-ASCII whitespace rules, complete
grapheme segmentation, bidi/visual order, script shaping, kerning across
style boundaries, glyph runs/caches or shaped caret positions. The callback
is a measured-unit seam; integrating HarfBuzz likely requires a richer
run-shaped interface for contextual scripts and reshaping at line breaks.
Do not assume independently measured glyphs are sufficient for Arabic,
Indic writing or emoji.

The [optional real-font shaping checkpoint](portable-shaping.md) now qualifies
HarfBuzz with Latin, CJK, combining characters, Arabic, Indic and emoji fixtures
and an intentionally restricted LTR measurement adapter. Next: preserve
positioned glyph runs, itemize/reflow complex scripts and represent
source/display ranges and full bidi selection (the later
[interaction checkpoint](portable-interaction.md) implements initial LTR
semantic selection). Then extend
table/marker geometry and implement clipping/drawing. Native R1/R2, Cairo
mutexes and Pixman TLS (C1a–C1c), x86-64 and big-endian m68k qualification
remain explicitly open. No AROS binary was produced.

The [navigation checkpoint](portable-navigation.md) adds optional code
header geometry and strict action hit regions, distinct from caret snapping.

The [Unicode segmentation checkpoint](portable-unicode-segmentation.md)
adds an optional, bounded soft-break provider within text-leaf prose
spans; the default headless layout stays dependency-free.
