# Unicode source-inspection profile for literal Markdown blocks

Date: 2026-12-18. Advances the composed bidi page's literal-block path
from the restricted LTR profile to a bounded, source-order Unicode
inspection profile. No change to the original/default LTR viewer,
prose UAX #9 paragraph processing, dependency versions, native AROS
ABI, or independent Cairo/Pixman qualification. The preceding vertical
navigation/drag-scroll checkpoint CI run 50378364096 passed.

## Policy and Unicode references

Consult [UTS #55, Unicode Source Code Handling](https://www.unicode.org/reports/tr55/#Source_Code_Display)
(especially sections 4.1 and 4.2) and [UAX #9, Unicode Bidirectional
Algorithm](https://www.unicode.org/reports/tr9/#Higher-Level_Protocols).
Source notation requires different handling from ordinary paragraphs:
lexical structure matters. UTS #55 recommends language-aware atom ordering
and preserving the normal shaping/directional effects when indicating
invisible characters. This checkpoint is deliberately **not UTS #55
conformance**, a normal-language reading mode, a complete Trojan Source
detector, or a claim that visually inspected source is safe to execute.

The chosen provisional inspection mode:

- Keep physical source lines, tabs, ASCII syntax, punctuation, numbers
  and script islands in source order. Only contiguous same-script RTL
  letters and their grapheme marks form a locally shaped RTL island;
  boundaries such as spaces and operators do not enter the island.
  Hebrew/Arabic words can be readable without letting them reorder
  source delimiters around the word. Multi-word RTL comments and strings
  are not yet natural-language bidi paragraphs; grammar-aware atoms
  are a future stage. The same rule applies to inert raw HTML.
- Display all 12 Unicode Bidi_Control scalars explicitly, even on a
  provider with older character-property data. The inspection mode
  also labels Cf/Cc/line/paragraph separators, CGJ, variation selectors,
  and orphan marks. Ordinary CR/LF and tabs retain their structural
  literal meaning. Joining and variation controls within an affected
  extended grapheme are shown as labels for the whole grapheme.
  This intentionally **does not apply their normal directional or
  joining effects**, so the inspection profile must not be confused
  with an effect-preserving UTS #55 viewing mode. Full
  Default_Ignorable_Code_Point coverage, confusable detection and
  language-specific lexical analysis remain separate.
- Compatible LTR spans keep the existing style/explicit-fallback
  selection. The expanded direct path tries the style face, regular
  face, then available explicit fallbacks.
  Same-script shaped runs preserve contextual shaping inside the run.
  If no usable glyph run exists for an individual grapheme, render
  ASCII code-point labels such as `[U+10FFFF]` rather than omit text or
  display ambiguous replacement glyphs. A labeled grapheme is atomic
  in selection and gets a consistent warning color/background even
  with lexical syntax colors disabled. If a label cannot itself be
  rendered within budget or cluster geometry is incompatible with the
  grapheme map, fail atomically.
- Copy selection and copy-code continue to operate on the **original
  parsed semantic UTF-8 bytes**, including controls. They never copy
  synthetic labels or reverse RTL letters. This does not promise raw
  Markdown byte-for-byte export (MD4C normalizes source constructs);
  actual clipboard behavior, warning/confirmation policy and source
  export remain native gates. Copied controls may still have their
  normal effects in other applications.

## Implementation and limits

The same optional Cairo literal adapter uses the unchanged layout
interface, but its measurement callback may consume a bounded
script island or one EGC from a tab/newline-delimited segment.
The normal, safe legacy LTR span retains its exact measurement/raster.
For non-ASCII the optional pinned grapheme provider validates the
retained cluster starts, and caches the boundary flags for the current
segment only. On missing glyphs or incompatible grouped geometry,
the callback retries by EGC for the rest of that candidate instead
of repeatedly probing the whole suffix.

The same deterministic exact-unit shaper is called for measuring,
drawing and building retained caret geometry. RTL glyph clusters
have reversed logical endpoints but increasing visual X; selection
is still the original logical interval. Label glyphs share the
original grapheme's one cluster. The layout remains a normal
physical-line literal layout; no code wrapping, tab semantics,
header/copy hit, syntax byte map, or raw HTML execution change.
Retain newline edges and structural blank lines; LTR legacy still
does not receive this optional bidi-source policy.

Existing aggregate literal byte, fragment, line and glyph limits and
page extent limits remain in force. Each measured segment is bounded
by 64 KiB; label expansion has the same shaped byte limit. No new
global document/font cache. The page statistics now include
`literal_rtl_fragments` and `literal_escaped_fragments` (the latter
includes controls and missing-grapheme labels).

## Qualification

Run after the existing pinned dependency preparation with the same
Cairo, HarfBuzz, DejaVu and Noto CJK fixture fonts:

```sh
make BUILD=build/bidi-shape test-bidi-literal test-bidi-viewer
```

Five new focused groups (four literal, one viewer), plus updated old
RTL rejection cases and an expanded vertical movement oracle:

1. Hebrew and Arabic islands form actual RTL glyph/caret geometry;
   left/right boundaries of the Hebrew word are inside the surrounding
   ASCII quotes. The two words copy in logical byte order, and selection
   paints only the word rectangle. Reflow and code copy preserve the
   61 semantic UTF-8 bytes.
2. All 12 Bidi_Control scalars, ZWSP, LS, PS, a missing noncharacter
   and a variation-selector grapheme yield 17 visible labels.
   4,712 stable warning-background pixels with syntax on/off;
   332 exact copied semantic bytes. No interior control/EGC caret;
   pointer midpoint snaps to one of the original endpoints.
3. A composed Unicode-code/HTML screenshot including RTL words,
   marked RLO/isolate/missing character, and inert markup. Literal
   fragment and glyph budget exhaustion rejects the complete page.
4. Han letters produce two explicit missing-grapheme labels without
   fallback. With Noto Sans CJK loaded through the existing explicit
   fallback portfolio, the same code produces actual CJK glyph ink
   and no labels.
5. The shared controller selects a Hebrew word with visual-left/Shift,
   then a control label as one visual step; copy yields eight and
   three original UTF-8 bytes respectively. Width resize preserves
   the latter selection/affinity with no history push.

The expanded vertical oracle covers 1,864 queries across 233 stops,
including source RTL islands and a control label. Overall normal
regression: **139 focused groups**, 91,707/91,707 Unicode bidi character
cases, 1,187/1,187 graphemes, 703/703 display inputs (968 scopes);
semantic oracle 691/703 + one crash-only + eleven known differences,
zero new findings. Optional adapter ASan/UBSan passed (local leak
detection disabled; CI enables it). Fresh default optional-bidi build
also passed the literal/viewer suites. All six previous bidi PNGs
preserve their local hashes; the new image is identical in normal
and sanitized runs, SHA-256:

```
56a755a01cbfc7dcfcbba7c75d9ff5b86f6698771d93baf7da9ff363f89d393c
```

CI artifact: `markdown-bidi-unicode-literal-preview`.

## Remaining gates

A full UTS #55 profile needs language-aware atom boundaries (the
optional syntax highlighter is not a grammar/security parser),
effect-preserving visualization of joiners/variation selectors and
directional controls, complete default-ignorable policy, and tests
for comments, strings, confusables and mixed-direction identifiers.
The present label mode is useful for source inspection in the interim.
Inline code still uses the prose/inline profile, not this literal-block
inspection policy. Native font discovery, emoji/color fallback,
complementary Unicode corpora, Cairo/Pixman threading/endianness,
RastPort transfer and the actual DataTypes class/clipboard/key/timer
bindings remain unqualified. See [native acceptance](native-next.md).
