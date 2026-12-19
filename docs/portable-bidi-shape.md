# Directed line shaping and Cairo pixel checkpoint

> Checkpoint record. Limits, refusals, spacing and fitting have changed since:
> see [the page compositor as it is now](bidi-compositor.md).

Date: 2026-12-18. Optional host proof, NOT a native DataType or a
bidirectional document layout release.

## Why a separate line path?

The [logical display projection](portable-display-paragraph.md) and
[pinned bidi analysis](portable-bidi.md) resolve a whole paragraph, but
the existing page renderer assumes fragments and shaping clusters
progress left to right. Flattening RTL visual glyphs into that geometry
would break carets, hit testing and selection. Instead, add a separate
line-shaping seam with the same font model and explicit logical ranges.
Existing portable core, Cairo page, viewer and their CI profiles retain
their previous contract; the optional line-only renderer is not selected
by the page build or exposed as native support.

## Contracts

- `amdt_bidi_shape_analyze` builds one scoped grapheme/break analysis and
  UAX #9 paragraph resolution on the immutable display projection.
  The analysis borrows the projection; it is reused when shaping a
  physical line or a line after reflow. The caller supplies the logical
  half-open byte range and paragraph index, excluding the paragraph
  separator. This checkpoint does not select line break opportunities.
- `amdt_bidi_shape_line` obtains L1/L2 visual runs from the resolved
  paragraph. Both line endpoints and bidi-run boundaries must be EGC
  boundaries (fail closed otherwise). Itemize inside each directional
  run by explicit HarfBuzz script, style, link and image metadata.
  Common/Inherited EGCs inherit the preceding explicit script inside
  that directional run, or the first upcoming explicit script if
  leading; a wholly neutral run uses Common. This is a bounded initial
  script policy, not comprehensive Script_Extensions, paired
  punctuation or language-tailoring resolution.
- Cross-style EGC: the first scalar supplies its font/style. Link or
  image ownership is retained only when it is uniform across the
  complete EGC; otherwise the cluster has no independent link/image
  activation metadata. This avoids splitting a combining mark,
  variation selector or conjunct merely to give it an independent style
  or clickable caret. It is a proposed visual policy, not yet an
  accessible pointer/keyboard contract.
- Reverse the **item descriptors** inside odd-level runs, not the UTF-8.
  `amdt_hb_shape_range` adds the item with logical pre/post context
  scoped to its directional physical line run, explicitly sets script,
  direction and boundary flags, then normalizes HarfBuzz cluster
  indices to item-relative UTF-8 bytes. Contextual joining is preserved
  across link/style boundaries, but ligatures and positioning are not
  promised across separate font or semantic items. Reshape at physical
  line boundaries; never join Arabic letters across visual lines.
  HarfBuzz handles glyph mirroring; do not mirror codepoints first.
- Each visually ordered item retains logical display offset/length,
  level/script, style, link/image ID, its exact borrowed face cookie,
  owned glyphs and visual x/advance. Font portfolio retries the whole
  item on missing glyphs only. Nothing is reordered for clipboard copy.
  No geometry or glyph cluster starts are permitted inside an EGC.
  Ligatures may contain several EGCs (no intermediate caret policy
  yet); reject negative total cluster widths and vertical advances.
- Input remains capped by the display/bidi provider (64 KiB, 1,024
  paragraphs); a physical line has a 1,024 item and 262,144 glyph cap,
  five face candidates, checked 32-bit 26.6-pixel advances and atomic
  failure cleanup. The line owns its shaped glyph arrays independently
  of the analysis/projection, but the font objects must outlive drawing.
  Repeated contextual validation and shaping require measurement before
  native latency/memory claims. No mutable global document cache, no
  native ABI or unaligned/endian-dependent source reinterpretation.
- Initial accepted scripts: Latin, Hebrew, Arabic, Greek, Cyrillic,
  Devanagari, Han, Hiragana, Katakana plus Common/Inherited EGCs under
  the stated policy. Unsupported/mixed-script EGCs, missing glyphs,
  tabs/mandatory separators within the range and format controls
  anywhere in the paragraph fail closed. A control outside the line
  can affect embeddings inside it, so it is not enough to reject only
  controls within the line. Full directional isolates/overrides, ZWJ/
  ZWNJ, emoji/color rendering and control presentation remain future
  work (the underlying provider has broader bidi conformance).
- `amdt_cairo_render_bidi_line` uses the existing exact HarfBuzz/
  FreeType/Cairo font objects, fallback selection, color/underline/
  strike rules and raster font options. Renders one preselected line,
  fixed left inset, shared baseline, white opaque ARGB32 and viewport
  clipping. Intended as pixel proof only, not alignment, scrolling,
  full-paragraph reflow, bidi selection highlight or links actually
  clickable in this path. No font discovery/network access.

## Reproduce and evidence

```sh
make deps
make unicode-deps
make bidi-deps
make BUILD=build/bidi-shape test-bidi-shape
```

Seven focused host groups:

1. Mixed Latin/Hebrew/numbers: RTL styled link items descend in logical
   byte order while x increases, numbers remain LTR, bold uses the
   correct face. All logical bytes covered exactly once; selection
   conversion and copy recover logical display text. Shaped glyph arrays
   survive release of the projection (fonts still borrowed).
2. Arabic contextual shaping: three beh letters split by a link yield
   exactly the same joining glyph IDs as the uninterrupted word,
   not isolated forms. Item ranges are validated, clusters relative.
3. Paired parentheses mirror through HarfBuzz with the same glyph IDs
   as the opposite LTR parenthesis; subline and invalid endpoint tests.
4. Linked base letter and unlinked combining accent form one glyph/
   EGC, no unsafe link ownership; Han uses the explicit CJK fallback.
5. Nonzero paragraph offsets after structural hard break, separator
   exclusion and format-control rejection even outside the chosen line.
6. Physical-line contextual isolation, unavailable font failure, and
   item-limit overflow (1,025 linked items rejected atomically).
7. Cairo pixels of `AROS — [שלום](#) 123 **مرحبا** (2026) | Markdown`
   (DejaVu Sans/Bold) rendered into 620 × 64 image with 192 blue link
   pixels and 701 dark glyph pixels on the local host. Repeat rendering
   matches byte-for-byte; normal and sanitized PNG SHA-256 both
   `b0e19866cb980419ae3341040186161654acfd409360d3349f1e8b7bd1057497`.
   Pixel counts and hash are evidence for the host/font versions, not
   hardcoded cross-platform hashes. CI uploads the real raster
   `markdown-bidi-line-preview` artifact.

Existing regression: all 96 focused normal host groups, 703/703 display
input differential (968 scopes), 1,187/1,187 Unicode grapheme cases;
semantic oracle remains 691/703, one crash-only, 11 known differences,
no regression. Unicode character bidi corpus stays 91,707/91,707.
Existing Latin demo SHA-256 unchanged
`0bea233abea4308c042a777c960b1175e6e7898e25875265b0d79483371082a5`.
New seven groups and host shaping/Cairo both normal and ASan/UBSan
passed; optional Unicode adapter, bidi corpus and Unicode Cairo also
passed with sanitizers. Local leak checks disabled as before; CI retains
leak checking. Previous bidi commit CI succeeded. The SheenBidi compiler
warning and all native qualification are still open.

## Next steps to integrate into page/viewer

1. The [bounded Unicode line fitting checkpoint](portable-bidi-wrap.md)
   now adds exact whole-display fit/reshape, logical consumed gaps and
   mandatory separators, overflow, bounded/cancellable probes and a
   wrapped-scope Cairo proof. Native memory/latency and full line-break
   conformance remain open.
2. The [bidirectional geometry checkpoint](portable-bidi-geometry.md)
   adds visual cluster geometry, dual affinity, visual traversal,
   discontiguous logical selection, exact link hits and logical copy with
   retained Cairo rendering (six focused groups). Whole-document and
   actual viewer gestures remain open.
3. Integrate paragraph lines while preserving tables/cells, nested lists,
   fenced code horizontal scroll, history and scroll behavior. Review
   paragraph alignment, explicit controls and security policy, full
   script coverage and emoji.
4. Complementary class-based BidiTest, full line-break conformance,
   allocator-injection, memory budgets and native hosted x86-64/m68k
   qualification; only then choose production provider and ABI.

No changes to AROS SDK, upstream Cairo/Pixman/SheenBidi, or any other
repository.
