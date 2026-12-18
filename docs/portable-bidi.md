# Portable bidirectional analysis checkpoint

> Historical SheenBidi 2.7 checkpoint. See the [Unicode 17 qualification](portable-sheenbidi-candidate.md) for the current optional default.

Date: 2026-12-18. Host qualification only; not native RTL rendering.

## Provider decision

The Unicode Bidirectional Algorithm ([UAX #9](https://www.unicode.org/reports/tr9/))
is a paragraph-level operation, not a per-span language heuristic or a
HarfBuzz replacement. HarfBuzz shapes a logical run with a supplied
direction; Cairo draws glyphs. Neither operation alone determines the
visual order of a mixed paragraph.

- AROS's [utf8proc.library function table](https://github.com/aros-development-team/AROS/blob/4bdb4827f9d4103be334f62381a2b6b618a5a711/workbench/libs/utf8proc/utf8proc.conf)
  exposes Unicode properties and grapheme segmentation, but not complete
  paragraph-level UAX #9. Keep it and charset.library in the native
  investigation; do not implement UAX #9 anew from property lookups.
- [FriBidi](https://github.com/fribidi/fribidi) is a mature LGPL bidi
  implementation. Searches of the AROS, contrib and ports repositories
  did not identify a ready-to-use port; the
  [SDL3 AROS patch](https://github.com/aros-development-team/contrib/blob/918b13c7488849e71a8d9a8abd5e0e46bb9d521d/SDL3/main/SDL3-3.4.12-aros.diff)
  undefines HAVE_FRIBIDI_H and SDL_FRIBIDI_DYNAMIC. This is evidence of
  that configuration, not proof that no external port exists.
- [SheenBidi v2.7](https://github.com/Tehreer/SheenBidi/releases/tag/v2.7),
  commit `e667eb3a63ee704194f8d94834d8e12b18db5b21`, is the candidate
  for this checkpoint. Apache-2.0, portable C, no required third-party
  runtime dependency, explicit-length UTF-8/16/32 support, Unicode
  **15.1.0** matching the pinned libunibreak grapheme corpus, distinct
  paragraph and line APIs. This is a deliberately aligned pin, not a
  recommendation to freeze the Unicode version indefinitely or a claim
  that this is the latest release. Retain the upstream license and
  applicable Unicode data notices in any native distribution.

`tools/fetch_sheenbidi.py` verifies SHA-256 for 61 exact upstream files
including the license and character corpus. The source is not forked,
modified or checked into this repository. No changes to the default
core, Cairo, Pixman, native library ABI or other AROS repositories.
Optional C99 unity build follows the provider's own build configuration.

## Contract and ordering

`amdt_bidi.h` / `amdt_bidi.c` implement a bounded internal analysis
adapter. Input can be the existing logical display scope or explicit
UTF-8; reject malformed, overlong, surrogate and out-of-range encodings.
Own a private native-endian UTF-32 array and a scalar-to-UTF-8-byte
boundary map (never reinterpret source bytes as machine words).
No mutable global document cache; per-analysis task ownership. Maximum
64 KiB input and 1,024 paragraphs, with empty input legal. Reject
out-of-range, zero-length, mid-scalar and cross-paragraph line requests.
The adapter releases its allocations and acquired provider objects on
failure; systematic provider-internal allocation-failure injection is
still pending.

P1 paragraph boundaries are determined by SheenBidi, including CRLF
as one separator. A structural Markdown hard break projected as LF starts
a fresh bidi paragraph; soft Markdown breaks already collapse to spaces.
Explicit Unicode paragraph separators also obey P1. Each scope (heading,
prose, cell, tight-list inline group) stays independent; do not resolve
paragraph direction separately for bold/emphasis/link leaves. Supported
base-direction requests: explicit LTR/RTL, automatic first-strong
direction with either LTR or RTL fallback. The automatic default for
prose is proposed to be LTR fallback, not an immutable user policy.
Code-block direction and presentation of directional controls must be
decided at renderer integration.

Store logical scalar ranges and pre-line embedding levels; X9 excluded
characters are explicitly identified. After wrapping, request L1/L2
for each nonempty line in the **same** resolved paragraph. Return
visually ordered directional runs with their original logical byte
ranges (even=LTR, odd=RTL), validate exact coverage and no overlap;
line results own their ranges and outlive the analysis. A line's
trailing whitespace can change level under L1 without re-resolving
the paragraph. Callers must independently respect grapheme boundaries.

For actual rendering: intersect the logical runs with font/script/style
ranges without breaking graphemes, shape logical input using the correct
HarfBuzz direction/context, position runs in L2 order and retain
logical byte/caret mapping. Do not reverse UTF-8 or pre-mirror glyphs;
L3 mark placement and L4 mirroring need actual shaping evidence.
Visual selection and link hit testing will require affinity at
direction transitions; copy remains logical. X9 controls are not
independent visible glyphs/carets. Deliberately review misleading
directional overrides in code and link targets (display is not
authorization). The existing graphical renderer has not been changed.

## Evidence

Run from the repository root:

```sh
make deps
make SHEENBIDI_VERSION=2.7 bidi-deps
make BUILD=build/bidi SHEENBIDI_VERSION=2.7 test-bidi
```

- **91,707/91,707** official Unicode 15.1
  [BidiCharacterTest.txt](https://github.com/Tehreer/SheenBidi/blob/e667eb3a63ee704194f8d94834d8e12b18db5b21/Tools/Unicode/BidiCharacterTest.txt)
  cases, zero failures. The test uses the adapter, not merely the
  upstream test runner: it compares paragraph base level, resolved
  line levels and scalar visual order excluding X9. All input lines
  must be parsed and the expected case count enforced. This corpus
  covers single-paragraph, single-line cases through rule L2; it does
  not by itself constitute full UAX #9 conformance.
- Two focused contract groups: malformed UTF-8, exactly/over bounds,
  all-X9 input, CRLF and paragraph separation, nonzero paragraph/line
  offsets, invalid requests, independent line lifetime, explicit vs
  auto base and line-specific L1; logical Markdown mixed Latin/Hebrew/
  Arabic scope with a link spanning nested style leaves and semantic
  selection mapping for visual-run ranges.
- Normal and ASan/UBSan passes on x86-64 Linux host. Local leak checks
  disabled under existing host restriction; CI enables them. GCC emits
  a `-Wstringop-overflow` warning in upstream SBLine's inlined allocation/
  initialization path (compiler considers zero-run allocation possible).
  Adapter rejects empty line ranges and checks nonempty run coverage;
  no sanitizer fault in the corpus or boundary tests. Do not suppress
  the warning or claim a proven false positive until native compiler/
  allocation-path qualification.
- Optimized host object estimates (`size`, excluding debug metadata):
  provider 77,762 text bytes, adapter 3,157 text bytes, zero data/BSS
  reported for both. Not native binary size or worst-case heap usage.
- Previous commit's CI succeeded. Local baseline regression and Markdown
  differential unchanged: 56 core/layout/selection/display groups,
  703/703 display inputs (968 scopes), semantic comparison 691/703,
  one crash-only and 11 known differences, zero new findings.
- CI adds fetched pinned corpus, normal test and sanitized test to the
  existing job without changing the default link profile.

## Next gates

1. The complementary [Unicode conformance audit](portable-unicode-conformance.md)
   now passes all 770,241 expanded BidiTest cases including long embedding
   sequences. Continue with adversarial/many-paragraph inputs, allocation
   failures, memory/time budgets, task isolation and native compiler warnings.
2. The [directed line shaping and Cairo checkpoint](portable-bidi-shape.md)
   now integrates run ordering, grapheme-safe script/style items, explicit
   shaping context, Arabic joining, bracket mirroring and a real mixed
   line raster proof. The [bounded fitting checkpoint](portable-bidi-wrap.md)
   then adds whole-display candidate fit/reshape and mandatory separation
   with real wrapped-scope rasters. Complete line-break conformance,
   visual carets, selection and link hit testing, isolates, controls and
   actual page integration remain open. Keep the previous
   renderer as fallback/reference.
3. Once SDK/runtime available, qualify source/build/license/allocator
   choices on AROS hosted x86-64 and big-endian m68k. Compare native
   Unicode versions and update pinned providers coherently if necessary.
   No new shared native library is required by this portable proof.
4. Native bitmap/DataTypes adapter, clipboard, opening links and
   independent Cairo mutex/Pixman TLS remain outstanding.

