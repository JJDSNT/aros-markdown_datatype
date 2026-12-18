# Portable viewport performance and explicit Unicode font fallback

> Later checkpoint: [optional mixed-script LTR shaping and reflow](portable-mixed-script.md)
> extends the restricted profile within one semantic span. The evidence
> and limitations below describe this original checkpoint; paragraph-wide
> itemization, bidi and native acceptance remain open.

Date: 2026-12-18. Advances R2/R3/R5 on top of the
[portable viewer controller](portable-viewer.md). This is serialized
Linux-host evidence, not native graphics-stack or concurrency acceptance.

## Vertical ink index

The pre-existing renderer traversed and shaped every fragment on every
viewport redraw, relying on Cairo clipping even for lines far outside
the viewport. The optional `amdt_cairo_page_prepare_viewport` now builds
an immutable, page-local array of conservative vertical ink extents for
repeated rendering. It records each line once using the same actual
drawing code and font options, with an integral translation to a
line-local coordinate system. It queries Cairo recording-surface ink
extents (see the [Cairo recording surface manual](https://cairographics.org/manual/cairo-Recording-Surfaces.html)),
discards the temporary recording, unions the line's logical selection
box with the recorded bounds, and reserves a four-pixel rasterization
guard plus one pixel for integer bounds conversion. This accommodates
glyph overhang, marks, code controls, list markers, rules and selection
rather than incorrectly using only the text advance box.

A monotone prefix maximum of bottom extents and suffix minimum of top
extents bound the candidate interval via binary search. Individual
lines whose conservative bounds miss the viewport are skipped. Original
painter order is retained. Table backgrounds remain a linear scan but
offscreen boxes are skipped before drawing. Horizontal glyph culling is
not attempted: visible lines may contain long horizontally clipped spans.

The index is a best-effort optimization, not a new required backend:
- At most four int32 fields per line (16 bytes on the qualified host),
  bounded by the existing 100,000-line limit (1,600,000 bytes).
- Only pages with at least 32 lines and outer geometry within 1,048,576
  pixels on each axis are candidates. Nonfinite/unsuitable extents,
  allocation failure, missing Cairo recording surface capability or
  failure recording any line means the entire index is discarded.
- The viewer prepares once per page, and prepares the replacement page
  before a successful width resize. Height-only resize does not rebuild
  the index. The original standalone page constructor remains lightweight;
  a direct consumer opts in by preparing the page.
- No global cache, synchronization assumptions, I/O, repeated recording
  surfaces kept alive, native pixel-format changes or parser rerun.
  No new mandatory library dependency.
- `AMDT_DISABLE_INK_INDEX` disables compilation/use of recording surfaces.
  The same renderer supports a per-call forced full reference path via
  `amdt_cairo_render_profiled`; optional stats count lines examined/drawn,
  fragments drawn and cells drawn. This is useful for native differential
  qualification. Native build should start with the full baseline if the
  backend capability/precision has not been tested and opt in only after
  passing pixel comparisons on its actual target.
- Index preparation is synchronous and shapes/draws each line once into
  temporary recordings. It trades upfront build cost and a small index
  for repeated scroll savings. It is not a retained glyph cache, and is
  not an assertion of constant-time initial layout, guaranteed worst-case
  line culling or identical rasterization on every font/backend.

## Explicit font fallback

The Cairo portfolio now includes up to four optional, ordered fallback
faces in addition to its style and heading faces. The consumer supplies
scalable fonts and their sizes; there is no system font discovery,
automatic network or filesystem font load, or bundled new font data.
Initialize the complete provisional portfolio (including its fallback
array) before use.

`amdt_hb_shape_ltr_span` implements the existing conservative measured
single-script LTR profile and explicitly returns missing-glyph runs.
The shared Cairo selector attempts the primary style face, then retries
the entire span on the ordered fallbacks only if the preceding face
reported missing glyphs. Invalid UTF-8, unsupported script/direction,
directional controls, shaping failures and resource errors are not
silently handled by substituting a font. If no face covers the span,
layout still fails explicitly. Measurement, painting and caret hit tests
use the identical selection rule and exact HarfBuzz/FreeType face/scale;
no glyph ID is drawn with a different font. Logical byte offsets and
cluster selection are unchanged across reflow.

The proof supports separate Latin, Han and Devanagari spans (e.g.,
`office 漢字 क्षि ação`) using DejaVu Sans, Noto Sans CJK and
Noto Sans Devanagari. Full single-script fallback preserves shaped
conjuncts rather than replacing individual codepoints. Face size,
weight, style and coverage are those supplied by the caller; a fallback
may lose the original style's appearance. Each font has the existing
64 MiB input cap, and font buffers are currently copied for both
HarfBuzz and FreeType. Additional large fonts therefore need an explicit
native memory budget, particularly on m68k; none is loaded by default.

Still open: per-script itemization within a contiguous mixed-script
span, bidirectional paragraphs/isolates, Unicode line breaks for
unspaced CJK, extended grapheme policy across style boundaries, automatic
font discovery and font/style matching, emoji/color rendering and
localized/native Unicode services. RTL and unsupported mixed spans
continue to fail explicitly. No change to charset.library, Cairo,
HarfBuzz, Pixman or MD4C upstream was required.

## Host evidence

- 1,280-line fixture (4,608 fragments, 512 table cells): typical 400x120
  viewport examined/drew only 6 lines, drew 32 fragments and 2 table cells.
  Eleven direct indexed/full reference bitmap comparisons were byte-identical
  over diverse vertical and horizontal scroll, clipped headings/combining
  marks, table/header regions, selections and changed reflow. A further
  fallback-font indexed/reference comparison passed.
- Six full reference redraws consumed about 0.037 seconds of process CPU
  time vs about 0.001 seconds for six indexed redraws in one local normal
  build; the one-time index took about 0.010 seconds. Timings are diagnostic
  only; tests assert exact pixels and traversal counts, not speedup.
- The font test verifies fallback metrics against direct selected faces,
  actual nonblank glyph pixels, a Devanagari conjunct indivisible at
  visual carets, exact 19-byte mixed selection copy, width reflow, a longer
  fallback document and explicit rejection of RTL/mixed/absent-glyph input.
- All 69 focused groups passed (20 semantic, 19 layout, 8 interaction,
  6 shaping, 16 Cairo), plus unchanged 703-case corpus (691 matches, one
  crash-only pass, 11 documented differences, no regressions).
  Normal and ASan/UBSan builds passed (leak detection disabled locally due
  to recorded host restriction; CI retains leak detection). System
  graphics libraries themselves are not instrumented. The optional
  no-index build also passed all 16 Cairo groups using the full path.
- Demo: 620x1293 pixels, 47 lines, 282 spans, normal/sanitized SHA-256
  `fa4c583b67d0389f0fb63b4ff69b355257418fef03cda4bf3ea0175ebeb91daa`.

## Next work

Retain/cache selected visible shaped runs with a measured per-instance
budget and eviction, accelerate table-box and hit-test traversal,
qualify the ink guard and fallback on native Cairo/RastPort with real
fonts, and measure initial layout/cancellation and memory costs.
Continue Unicode script itemization, wrapping and bidi as separate
correctness gates. The native acceptance checklist, Cairo mutex and
Pixman TLS/globals gates remain open.

The [Unicode segmentation checkpoint](portable-unicode-segmentation.md)
adds optional libunibreak grapheme/line-boundary analysis and conservative
CJK wrapping. Prior demo counts/hashes are historical.
