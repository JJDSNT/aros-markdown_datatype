# Cairo image rendering — first visual checkpoint

Date: 2026-12-18. This is the first complete host pipeline from Markdown
source to drawn pixels, advancing R3/R5 on top of the
[semantic core](portable-core.md), [layout](portable-layout.md) and
[real-font shaping](portable-shaping.md). It is not an installed AROS
DataType, and no upstream Cairo, FreeType, Pixman, HarfBuzz or MD4C source
has been modified.

## Build and reproduce

The core and the HarfBuzz-only target remain separately buildable. The
optional renderer uses public Cairo and FreeType APIs and the optional HB
adapter. On Ubuntu:

```sh
sudo apt-get install libharfbuzz-dev libcairo2-dev libfreetype6-dev fonts-dejavu-core
make deps
make test-cairo render-demo
```

The last command renders the original [Markdown fixture](../tests/fixtures/render.md)
to `build/markdown-preview.png`, using explicit DejaVu faces at a 620-pixel
page width. The optional host CLI also accepts other Markdown files:

```sh
build/amdt-render input.md output.png 620 /usr/share/fonts/truetype/dejavu
```

The PNG is build output, not a checked-in binary. GitHub Actions generates
it as a workflow artifact. Override `CAIRO_CFLAGS`, `CAIRO_LIBS`,
`HB_CFLAGS`, `HB_LIBS` and `CAIRO_FONT_DIR` as appropriate for the host.
The CLI reads at most 4 MiB and produces a single image up to 4096 pixels
in either dimension; longer documents need caller-driven viewports.

## Rendering contract

`include/amdt_cairo.h` hides all backend types. Each font pair loads the
same OpenType bytes and collection face index into HarfBuzz and FreeType.
The Cairo font face is created from that exact FT face (not a toy-font
name), using the same integer pixel size and unhinted outline profile.
HarfBuzz coordinates are 26.6 pixels with Y upward; convert to Cairo's
Y-down baseline and submit positioned glyph IDs using `cairo_show_glyphs`.
The drawn fragment's run advance and vertical metrics must match those
used in layout. No bytes are interpreted as glyph IDs. The initial profile
accepts scalable outline fonts; embedded bitmaps and color emoji rendering
are not qualified.

The font portfolio provides regular, bold, italic, bold-italic, mono and
heading face selection, with deterministic fallback to a configured
regular/bold face if a style variant is absent. This is **style fallback**,
not Unicode missing-glyph/font fallback. The page borrows an immutable
document and the font objects, copies the portfolio and owns its layout.
The caller must keep the document and font pairs alive until freeing the
page. A bitmap owns its Cairo surface independent of the page. A width
change builds a new layout of the existing semantic document.

Cairo can retain scaled fonts after a wrapper is released. The FT face,
FT library and backing-byte allocation are attached as Cairo face user
data so they live until the actual Cairo face is destroyed. HarfBuzz owns
its separate copy of font bytes. The proof uses a separate FT library per
font pair, not global mutable state; this duplicates memory and must be
reviewed for the m68k budget. Only the standalone diagnostic and test
process call Cairo's debug reset after all owned objects are released;
resident library code never resets global Cairo state.

The page uses a small content inset (12 px or less for tiny widths).
The renderer produces an opaque white premultiplied ARGB32 image viewport
with integer-pixel scroll offsets, clipping under Cairo's viewport clip.
The borrowed layout is still in 1/64-pixel content-relative coordinates.
The raw bitmap exposes native-endian rows and stride; a pixel accessor uses
a memcpy to a native word and returns canonical AARRGGBB. Do not treat the
raw address as a portable ARGB byte sequence. A native RastPort bridge will
need explicit stride and format conversion, alpha/target-depth policies,
and real little-/big-endian evidence.

Implemented visual cues: headings, regular/bold/italic/monospace styles,
strike, link color/underline (no activation), quote bar, simple list and
ordered markers, read-only task markers, thematic rule, code/HTML block
background and literal text, image alt text. At this initial checkpoint tables used a linear layout fallback; the
[table checkpoint](portable-tables.md) supersedes it with real column geometry. Marker width, nested quote bars, tight/loose spacing,
link hitboxes and code padding are intentionally minimal. A very narrow
viewport can clip markers or indivisible shaped words.

The serialized renderer draws all bounded logical lines underneath the
clip; it does not tile/cull by ink extents or reuse glyph runs. The simple
profile has a 100,000 fragment/line limit, 4096x4096 image limit (at most
64 MiB of pixel storage before backend overhead) and bounded font/shape
input. No cancellation preemption or total internal-library memory bound
is claimed. It inherits the conservative shaping profile: reject mixed
scripts within measured spans, RTL paragraph rendering, directional controls,
raw tabs and missing glyphs. The later [code checkpoint](portable-code.md)
handles literal tabs before shaping and preserves long code lines. The
separate HB run API can shape isolated RTL
spans; full bidi itemization, safe breaks, font fallback and Unicode
line/grapheme breaking still need implementation. The later
[interaction checkpoint](portable-interaction.md) supports cluster-based
LTR selection but not full bidi visual selection.

## Evidence (initial renderer checkpoint; later table/fixture results are in [portable-tables.md](portable-tables.md))

Linux x86-64, GCC C99, HarfBuzz 10.2.0, FreeType 2.13.3, Cairo 1.18.4.
The runtime-only environment used unmodified upstream FreeType 2.13.3
public headers and Cairo 1.18.4 public headers from the Sailfish OS
upstream mirror (a minimal local generated feature header enabled only
image/FreeType/PNG APIs, confirmed by linked runtime); these are in ignored
build directories, not committed. CI builds against installed development
packages independently.

- 17 semantic, 12 layout, 6 real-font shaping, 6 new renderer groups passed
  locally (41 total). The renderer verifies white empty pages, bounds,
  real glyph ink, link coloring and code background, repeatable pixels,
  crop/scroll, width-only reflow, unsupported profile failure and independent
  font-resource lifetimes.
- On the local fixture, the 420-pixel-wide test image yielded 159 blue
  link pixels and 6982 code-background pixels, stride 1680 bytes.
  A 150x100 viewport at offset (45,35) matched all 15,000 pixels of the
  corresponding full-image crop. The same test document reflowed from
  8 lines at 600 px to 10 lines at 160 px.
- Sample CLI image: 620x535 px, 20 logical lines, 137 shaped spans.
  Local SHA-256 of the generated PNG:
  `3dd836a36402e1fb319689b933cf6ddec1f21228224945925f8bc0e1442bdf3d`.
  Pixel/hash counts are local evidence, not expectations of identical
  rasterization across backend/font package versions.
- Local ASan/UBSan passed for the renderer suite and sample diagnostic
  (leak detection disabled due to the previously recorded local restriction;
  CI retains leak detection). The system libraries themselves are not
  compiled with sanitizers in this test.

## Next gates

Use this host renderer as the executable reference when qualifying the AROS
SDK: implement descriptor/BOOPSI and MultiView integration, qualify a
Cairo ARGB32-to-RastPort bridge with actual pixel tests, and complete the
portable Unicode/layout gaps. The planned Cairo mutex and Pixman TLS
workstreams are still open. This serialized profile does not advance C1a,
C1b or C1c, nor establish native x86-64 or big-endian m68k compatibility.

The [navigation checkpoint](portable-navigation.md) adds real copy-icon
rendering, exact link/button hits and anchor scroll resolution. Native
input, clipboard and external opener dispatch remain unqualified.

The [viewport and Unicode checkpoint](portable-viewport-unicode.md) adds
optional recorded-ink vertical culling and explicit whole-span font fallback.
The original full-draw reference and native qualification remain available.
