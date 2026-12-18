# Optional Unicode boundary analysis and conservative CJK wrapping

> Later checkpoint: [optional mixed-script LTR shaping and reflow](portable-mixed-script.md)
> extends the restricted profile within one semantic span. The evidence
> and limitations below describe this original checkpoint; paragraph-wide
> itemization, bidi and native acceptance remain open.

> The subsequent [Unicode conformance audit](portable-unicode-conformance.md)
> measures the complete Unicode 15.1 LineBreakTest corpus, distinguishes
> provider differences from the grapheme-safe profile and adds a strict
> known-difference regression gate. This historical pin uses 15.0 line
> data; see the [8.0.1 audit](portable-unibreak-candidate.md) for the
> current optional segmentation default.

Date: 2026-12-18. Advances R2/R3/R5 after
[viewport and explicit font fallback](portable-viewport-unicode.md).
This is a portable checkpoint; native qualification stays open.

## Dependency choice

Do not hand-code Unicode property ranges or confuse scalar boundaries,
grapheme boundaries, shaping clusters and line-break opportunities.
[UAX #14](https://www.unicode.org/reports/tr14/) describes line break
opportunities, including East Asian punctuation constraints.
[UAX #29](https://www.unicode.org/reports/tr29/) defines extended grapheme
clusters, including combining marks, emoji ZWJ sequences and Indic
conjuncts.

The candidate is [libunibreak 6.1](https://github.com/adah1972/libunibreak/tree/304585d8e2d63187507368d612c3d5fff1486368),
exact revision `304585d8e2d63187507368d612c3d5fff1486368`.
It supports Unicode 15.0 line boundaries and Unicode 15.1 grapheme
boundaries according to its pinned README (not the latest Unicode
revision). The 23 exact source/header/data/license and test files have
SHA-256 checks and remain outside Git. Compile the eight relevant C
translation units as C99. No dependency on a host GUI, ICU, locale,
Python at runtime or new AROS resident library; the default core still
links only its pinned parser. The current choice is a candidate for the
optional renderer, not a decision to replace AROS Unicode facilities.
Review native charset.library/utf8proc.library coverage and version
compatibility before choosing production providers. libunibreak's
zlib/libpng license, source notices and Unicode data terms must be
retained/reviewed for distribution.

```sh
make deps unicode-deps UNIBREAK_VERSION=6.1
make BUILD=build/unicode UNIBREAK_VERSION=6.1 UNICODE_BREAKS=1 test-unicode test-cairo render-demo
```

The default build (`UNICODE_BREAKS=0`) retains the previous Cairo
single-span/overflow profile. The new boundary adapter can also be
tested without Cairo or HarfBuzz via `make test-unicode` after fetching
the optional files. Enabled and baseline Cairo binaries have distinct
names. CI tests both, including sanitizer builds. Local pin verification
used each exact Git blob and SHA-256, rather than the system's installed
libunibreak binary.

## Portable contract

`amdt_unicode_boundaries` takes bounded explicit-length UTF-8 (max
64 KiB), validates it independently, and writes a one-byte flag map
representing boundaries AFTER each input byte. Interior bytes of a scalar
never acquire flags. Soft line opportunities require both the line and
grapheme algorithms. End of text is marked separately rather than as a
synthetic soft break. The provider may also set HARD on the final
byte as a synthetic end-of-text marker; consumers must distinguish
that sentinel from an actual mandatory separator. The [bounded Unicode
line fitting checkpoint](portable-bidi-wrap.md) does so while preserving
logical separator ranges and bidi paragraph direction. No output on validation, capacity or initial allocation
failure. Input and output must not overlap.

One temporary grapheme buffer (up to 64 KiB) is owned by each call. The
layout's optional break provider is invoked once per ordinary prose span
within a semantic leaf, bounded to 64 KiB of reusable scratch per builder.
The layout rejects invalid provider maps (including split UTF-8 scalars,
unknown flags, and synthetic end-of-span breaks), and handles allocator
failure and cancellation. Both top-level and temporary table-cell
builders release scratch. The default callback is NULL and preserves
the dependency-free layout behavior.

For 6.1, upstream `init_linebreak` and `init_graphemebreak` are
compatibility no-ops; no additional mutable global cache is introduced
by this adapter. Native toolchain/endianness and concurrent resident
lifecycle remain qualification gates. The eight optimized x86-64 host
objects total 108,382 bytes text/data/BSS by `size` (not linked binary
size, native memory or an m68k measurement).

## Initial renderer profile

This is deliberately narrower than full UAX #14 paragraph integration:

1. The existing semantic model, ASCII whitespace collapsing, hard/soft
   Markdown break handling and code rendering are unchanged.
2. For a prose span containing one Han, Hiragana or Katakana script plus
   Common/Inherited characters under the existing LTR checks, calculate
   Unicode soft positions and intersect them with *safe* HarfBuzz
   whole-run cluster starts (reject unsafe-break flags).
3. Verify that shaping every candidate segment independently reproduces
   the exact selected face, font metrics, concatenated glyph IDs, logical
   clusters, advances and offsets of the original full span. If any
   segment differs, retain the original no-break span/overflow policy.
   Propagate resource exhaustion rather than claiming a successful wrap.
   This deliberately trades more initial shaping for correctness.
4. Pass accepted cuts through the generic layout's existing greedy word
   flush path, without generating a space, line break in semantic copy,
   or a different node ID. Punctuation groups remain indivisible in
   the Cairo provider; if the viewport is narrower than a group,
   overflow rather than split the group. Links, selections, tab/code
   behavior, reflow, scrolling and ink indexing use the same geometry.

The analyzer covers other scripts and grapheme sequences, but this does
**not** implement full paragraph-wide UAX #14, cross-style-boundary
grapheme/caret logic, automatic mixed-script itemization, locale or
dictionary tailoring, bidi/UAX #9, or color emoji rendering. It does not
reinterpret Markdown literal/code spans; no wrap inside fenced code.
Unsupported mixed/RTL spans still fail explicitly. The original caveats
about font discovery/fallback and source/display mapping remain.
Optional wrap is not automatically enabled in AROS production builds.

## Evidence

- Pin verified 23 files, then compiled and linked optional boundary
  adapter from source (not the system libunibreak).
- **1,187/1,187** Unicode 15.1 official GraphemeBreakTest cases, via the
  pinned upstream copy, matched exact byte boundaries. Includes targeted
  tests for decomposed accents, flags, emoji ZWJ, Indic conjuncts,
  variation selectors, CJK punctuation, NBSP, CRLF, malformed UTF-8,
  embedded NUL and maximum-size input. Five boundary groups.
- Generic layout: legal breaks fill remaining line width rather than
  move a complete word to the next line, preserve existing layouts on
  failure, reject invalid maps and cancellation, don't segment code.
  Allocator failures exercised in both paragraph and table builds.
- Actual Noto CJK/Cairo linked text: an eleven-Han/punctuation-character
  hyperlink reflowed from one line to three at 110 px outer viewport.
  No closing punctuation at line start or opening punctuation at line
  end in the fixture, no horizontal overflow, all fragments linked,
  exact 33 UTF-8 bytes copied across visual wraps; selection rendered.
  Han + variation selector stayed together. Pure Hiragana and Katakana
  runs wrapped successfully; a fenced CJK code block remained one
  horizontally overflowing code line plus its header. Disabled adapter
  retained previous long CJK overflow.
- 76 focused groups passed across the core and optional renderer:
  20 semantic, 20 layout, 8 interaction, 6 shaping, 17 Cairo and 5 Unicode.
  Both baseline and enabled Cairo builds pass. The Markdown corpus
  remains 691/703 matches, one crash-only pass, 11 known differences,
  zero regressions. All normal and ASan/UBSan runs passed (local leak
  checking disabled per previous restriction; CI retains it).
- Normal baseline, enabled and both sanitizer demo PNGs were identical:
  620x1324 pixels, 48 lines, 291 shaped spans, SHA-256
  `0bea233abea4308c042a777c960b1175e6e7898e25875265b0d79483371082a5`.
  The historical Latin demo does not show CJK; separate real-font tests
  perform those renders. Only the grapheme corpus, not the complete
  Unicode line-break conformance corpus, was exercised here.

## Next gates

Add paragraph-level UTF-8/display mapping and script itemization with a
font-exact shaping/reflow strategy; evaluate native Unicode APIs before
making a provider mandatory. Then qualify UAX #14 conformance and
tailoring, UAX #9 bidi ordering, logical-to-visual caret/selection,
grapheme boundaries across style nodes, and native x86-64/m68k memory
and endian measurements. Coordinate with the independent Cairo mutex,
Pixman task-local storage and native DataTypes integration work. No
native qualification nor upstream library modification was performed.
