# Real-font shaping — optional portable HarfBuzz checkpoint

> Later checkpoint: [optional mixed-script LTR shaping and reflow](portable-mixed-script.md)
> extends the restricted profile within one semantic span. The evidence
> and limitations below describe this original checkpoint; paragraph-wide
> itemization, bidi and native acceptance remain open.

Date: 2026-12-18. Extends the [headless layout](portable-layout.md) and
[semantic core](portable-core.md); an advance toward R3/R5, not native
acceptance. MD4C v0.6.0 itself is unchanged. HarfBuzz is a separate optional
dependency; no graphics port or upstream library has been patched.

## What the original parser provides vs what this project adds

| Capability | MD4C | Markdown DataType project |
|---|---|---|
| Markdown syntax parsing | Upstream callbacks | Reused unchanged |
| Owned, immutable document tree | Caller responsibility | Implemented |
| Input bounds, validation, deterministic model teardown | Caller responsibility | Implemented for project allocations |
| Geometric reflow without reparsing | Not its purpose | Implemented, logical LTR proof |
| Shaping with real fonts | Not its purpose | Optional HarfBuzz adapter, scoped profile |
| Native drawing, BOOPSI, MultiView | Not its purpose | Still open |

## Build and boundaries

The existing `make test` still needs only MD4C, C99 and Python for the
diagnostic; the core archive does not link HarfBuzz. The optional
`make test-hb` uses the public `hb.h` and `hb-ot.h` interfaces via pkg-config,
plus fixed test font families installed on the host. On Ubuntu 24.04:

```sh
sudo apt-get install libharfbuzz-dev fonts-dejavu-core fonts-noto-core fonts-noto-cjk fonts-noto-color-emoji
make deps
make test-hb
```

`HB_CFLAGS`, `HB_LIBS` and the five `HB_FONT_*` paths in the Makefile are
overridable. No font files, HarfBuzz headers or library binary are committed.
The local runtime provides HB 10.2.0 but no development headers; validation
compiled against unmodified public headers retrieved from the upstream
10.2.0 tag in the ignored build directory, linking its installed runtime.
CI has an independent host job using Ubuntu packages and the sanitizers.
Neither job is AROS-native evidence.

## Interface

`include/amdt_hb.h` exposes a font object created from caller-owned OpenType
font bytes and a face index (including collections). The adapter copies bytes,
sets an immutable HarfBuzz OpenType font, and lets the caller select fonts
by style and size (regular, bold, italic, headings, code etc.). The test supplies
regular/bold/heading faces. No auto-discovery, system font naming, fallback
or synthetic style generation is implemented; that is a later integration
responsibility. Font creation has no file I/O.

`amdt_hb_shape()` accepts one already-itemized horizontal script/direction
span, or guesses its properties, with neutral language ("und"). It returns
an owned sequence of glyph IDs, logical UTF-8 cluster offsets, glyph
advances, signed offsets, unsafe-break flags, missing-glyph count, direction
and font metrics. Coordinates are in 26.6 pixels, Y upwards, not a binary
serialization. Glyph IDs are meaningful only with their original face/size.
Font metrics are not bounds of actual ink. The font can be reused while each
shape call creates a new buffer. AROS library lifecycle and concurrency
remain to be qualified.

The initial `amdt_hb_measure()` adapter plugs into the existing layout
callback without changing the document parser. It shapes the whole input
span (an ASCII-whitespace-delimited styled word, or a literal span)
as an indivisible unit. This prevents shaping only the suffix after a
ligature or contextual break. A renderer can reshape that same fragment
using the same style/font selection to generate glyphs; glyph arrays are
not yet retained in the layout cache. The subsequent
[Cairo renderer](portable-rendering.md) and
[interaction checkpoint](portable-interaction.md) implement drawing and
LTR cluster-boundary selection; actual glyph-ink hit testing remains open.

The standalone API demonstrates real RTL script shaping but does not do
paragraph bidi, script segmentation or language tailoring. The measured
layout deliberately rejects RTL, mixed-script spans, bidi controls, missing
glyphs and raw tabs, rather than emitting misleading geometry. The
[code checkpoint](portable-code.md) handles literal tabs as blank layout
geometry before reaching the shaping adapter. This is a
conservative per-span check; direction is not computed for the paragraph.
Very long words and CJK text without ASCII spaces can overflow instead of
being split. Even LTR text may need a richer run model for proper wrapping
and contextual shaping across markup boundaries. Full UAX #9, #14, #29,
positioned run caching, safe-break/reshape, font fallback, neutral
and mixed-direction segmentation are still open, including selection/caret
mapping back to original Markdown.

The adapter bounds font input (64 MiB), pixel size (1–512), span input
(64 KiB) and returned glyph count (262,144); it validates strict UTF-8 and
cluster bounds/order. Size and multiplication are bounded; glyph advances
are accumulated in a signed 64-bit value. This is not a bound on all internal
HarfBuzz allocations or work, nor a custom allocator for HarfBuzz.
The adapter uses standard allocation and releases fonts, runs and buffers.
Layout cancellation cannot preempt an active shaping call. The default
font cap and run caps are host proof values, not m68k resource-budget decisions.

## Evidence

Linux x86-64, GCC C99, HarfBuzz 10.2.0; DejaVu Sans/DejaVu Sans Bold,
Noto Sans CJK, Noto Sans Devanagari and Noto Color Emoji installed locally.
`make test-hb`: six groups passed.

| Sample | Local evidence |
|---|---|
| office | 6 characters -> 4 glyphs (ligature) |
| AV | 1670 vs 1752 in 1/64 px at 20 px (kerning vs two independent runs) |
| a + combining acute / á | Both one identical glyph and advance |
| ação | 4 glyphs, no missing glyph |
| سلام | 3 shaped glyphs, RTL clusters 6, 2, 0 |
| क्षि | 2 glyphs, no missing glyph |
| 漢字 | 2 glyphs, no missing glyph |
| 👩‍💻 | 1 glyph, cluster 0, no missing glyph |

Font SHA-256 (local evidence; CI may use different packaged revisions):

```text
57f73e11f51999432bf7ab22ce55b6f945d5eca1bf824404cfa9ec2e3718c84e  DejaVuSans.ttf
a4c5bc453ca281d90ea079e596da7ae0dfeb5777497c29ec254e76d97ff6f890  DejaVuSans-Bold.ttf
b76b0433203017ca80401b2ee0dd69350349871c4b19d504c34dbdd80541690a  NotoSansCJK-Regular.ttc
79a470365ccb210fa3c7d8d8ff2e005ef9d983cfd067f735a0caf7e15070ca9f  NotoSansDevanagari-Regular.ttf
dac5c27651082d6c53dab5081f50d2022ddf6877d730fa919cf6a4fc2af22de0  NotoColorEmoji.ttf
```

The 640-pixel logical layout of a heading and paragraph was resized to
1/64 pixel (2 -> 4 lines, explicit overflow). The tests confirm the measured
fragments match the direct run advances and heading font metrics, and
reject malformed UTF-8, over-limit input, invalid font data, mixed/RTL layout
spans, tabs and missing glyphs. Glyph counts here describe the fixture
fonts; they are not universal Unicode character or glyph counts.

All 17 previous semantic and 12 layout groups still pass. Local optional
ASan/UBSan succeeded with LeakSanitizer disabled due to the host restriction
documented earlier; CI retains leak detection. The installed HarfBuzz
binary is not sanitizer-instrumented by these application builds.
No AROS binary or cross-architecture execution was produced.

## Next gate

The [first Cairo rendering checkpoint](portable-rendering.md) now submits
positioned glyphs with the exact corresponding FreeType/Cairo face and scale,
validates real viewport pixels and generates a host PNG. Next: retain shaped
runs, segment/break mixed-script text and qualify the native font/Unicode
services, Cairo mutex and Pixman TLS changes on hosted x86-64 and big-endian
m68k.

The [viewport and Unicode checkpoint](portable-viewport-unicode.md) adds
explicit ordered fallback faces for whole single-script LTR spans.
Full itemization, automatic font discovery, Unicode line breaks and bidi
remain open.

The [Unicode segmentation checkpoint](portable-unicode-segmentation.md)
qualifies optional CJK boundary-driven wrap with safe HarfBuzz cluster
starts and exact independent-shaping verification. Full mixed-script
itemization/bidi remain open.
