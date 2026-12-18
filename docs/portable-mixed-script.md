# Optional mixed-script LTR shaping and reflow

> Later checkpoint: [logical paragraph display projection](portable-display-paragraph.md)
> adds a width-independent semantic/display map and optional whole-scope
> grapheme analysis. Visual bidi, cross-style shaping and rendering
> integration remain open. The evidence below describes this checkpoint.

Date: 2026-12-18. Advances R2/R3/R5 after the
[Unicode boundary checkpoint](portable-unicode-segmentation.md).
No new dependencies, native binary, or native acceptance.

## Scope and architecture

A mixed-script word previously failed even when all its characters were
covered by explicitly supplied fonts. Selecting one font per word and
letting HarfBuzz guess one script cannot model, for instance, Japanese
kanji + hiragana + katakana or a contiguous Latin/Devanagari term.

This checkpoint introduces a deliberately restricted script itemizer
(`amdt_itemize_ltr`) in the existing optional `UNICODE_BREAKS=1` profile.
It consumes the pinned libunibreak Unicode 15.1 extended-grapheme map
and HarfBuzz Unicode script properties, then produces contiguous semantic
UTF-8 byte ranges. The original default renderer and dependency-free
semantic/layout core keep their previous behavior.

- Explicit script allowlist: Latin, Greek, Cyrillic, Devanagari, Han,
  Hiragana and Katakana. Adjacent different scripts create a new shaping
  item only at an extended-grapheme boundary. Mixed explicit scripts
  within a single grapheme fail rather than divide that grapheme.
- Common characters from a restricted safe-neutral set inherit the
  preceding script (leading ones attach to the first explicit script).
  Inherited marks may remain attached to a base in the same grapheme.
  Unsupported or ambiguous Common code points, directional/format
  controls, RTL scripts and unknown characters fail in the mixed path.
- This is an explicitly limited contextual heuristic, motivated by
  [UAX #24, implementation notes](https://www.unicode.org/reports/tr24/#Implementation_Notes).
  It is not complete Script_Extensions or punctuation-pair resolution,
  a bidi algorithm, or a Unicode property table. Neutral punctuation may
  inherit an unexpected adjacent font; exact face comparison guards
  reflow. HarfBuzz script properties follow the available backend's
  Unicode version, not automatically the pinned libunibreak version.
- Resolve each item with the existing ordered style/fallback font
  selection. Shape each item using its own OpenType font and script.
  Flatten the resulting LTR glyphs into one logical fragment, retaining
  the exact face per glyph, global byte clusters, advances, offsets and
  maximum ascent/descent. Verify that cluster starts are also Unicode
  grapheme boundaries. Reject unsupported vertical advances, negative
  cluster widths, missing glyphs and resource limits. Single-script
  spans use the existing fast path without new per-glyph face storage.
- Measurement, glyph drawing, selection rectangles, caret hit testing
  and code syntax coloring now share this flattened cluster map.
  Cairo draws contiguous glyph groups of the same face; a glyph ID is
  never interpreted using another face. Geometry and semantic IDs remain
  unchanged across drawing and link/selection operations.
- The previous CJK wrap guard now also handles supported mixed runs
  containing Han/kana. For a legal Unicode soft opportunity, compare
  independent part shaping to the original composite: exact face per
  glyph, glyph IDs, logical cluster offsets, advances, glyph offsets,
  and aggregate maximum vertical metrics. If any part differs, keep
  the span indivisible and permit overflow. This avoids assuming that
  a script boundary itself permits wrapping. Non-CJK mixed words remain
  indivisible; fenced code keeps its original unwrapped literal lines.

The itemizer is nonempty-input, max 64 KiB, max 1,024 items and no
partial output on failure. The combined glyph limit is 262,144, matching
the existing standalone shaping limit. The item/map buffers and all
shaping data are temporary and per call; no additional global cache.
Allocation cost grows with input and glyph count; the temporary item
runs and flattened copy coexist during assembly. Native peak-memory,
failure reporting through the boolean layout measurement callback,
performance, endian and resident lifecycle qualification remain open.

## Reproduction

```sh
make deps unicode-deps
make BUILD=build/unicode UNICODE_BREAKS=1 test-unicode test-itemize test-cairo render-demo
```

`test-itemize` requires HarfBuzz headers/libs and the pinned Unicode
adapter but no fonts or Cairo. The two Cairo configurations have distinct
executables and CI exercises both (normal + sanitizers).

## Evidence (portable host)

- Five independent itemizer groups: seven distinct script classes,
  alternating Japanese scripts, leading/trailing neutrals, decomposed
  accents, Indic conjunct, Han variation selector, unsupported
  mixed-direction/control/emoji examples, malformed UTF-8, embedded NUL,
  64 KiB limit and exactly 1,024 items versus rejected item overflow.
- Real mixed-font non-CJK fixture `officeक्षिБΩé` (25 semantic bytes),
  one logical fragment with multiple faces. Independently split styled
  reference has five fragments and the same exact fonts. The two
  renderings match all 20,400 pixels (400 x 51), with identical layout
  advances and height. Every sampled caret is monotone, does not enter
  the Indic conjunct or decomposed accent, and the selected conjunct copies
  exactly. Missing required Indic font and ambiguous RTL/control input
  still fail; disabled optional profile fails the original mixed input.
- A linked mixed Latin/Han/kana word (40 UTF-8 bytes) reflows from one
  to four lines at 110 px width with no horizontal overflow. Every
  resulting fragment remains clickable, summed advances equal the wide
  layout, selected content copies exactly and actual selection is rendered.
  The same mixed code word stays one horizontally overflowing content
  line plus header, with exact code bytes and terminal newline.
- **83** focused groups across the full optional profile: 20 semantic,
  20 layout, 8 selection/action, 6 shaping, 5 Unicode, 5 itemization and
  19 Cairo. All normal and ASan/UBSan runs passed (local leak checking
  disabled under the existing host restriction; CI retains it).
  Previous Unicode 15.1 grapheme corpus still 1,187/1,187. Markdown
  corpus stays 691/703 matches, one crash-only pass, 11 known differences,
  zero regressions (652/652 CommonMark matches).
- Existing Latin demo PNG unchanged across normal baseline, optional and
  both sanitizer builds: SHA-256
  `0bea233abea4308c042a777c960b1175e6e7898e25875265b0d79483371082a5`.
  Real mixed-font rendering is exercised by tests, not depicted in that
  Latin PNG. Host headers available locally omit recording-surface
  support, so indexed rendering locally retains the full reference
  fallback; CI uses the distribution's full Cairo development package.

## Remaining gates

This is itemization of a **contiguous layout span within a semantic
leaf**, not the full paragraph or a styled display stream. The next
step is a bounded paragraph representation mapping displayed UTF-8
to semantic node/range boundaries across style changes and collapsed
whitespace. Then evaluate a complete Unicode bidi engine (UAX #9),
Script_Extensions and contextual neutral resolution, cross-style
grapheme/caret policy, line-break corpus and per-line reshaping;
preserve semantic copying versus visual order. No claim of Arabic,
Hebrew or RTL visual support, automatic font discovery, color emoji,
dictionary breaking or paragraph-level UAX #14 conformance. Evaluate
AROS charset.library and utf8proc.library interfaces before choosing
the production providers. Native x86-64/m68k, Cairo mutex and Pixman
TLS qualification still stand as independent acceptance gates.
