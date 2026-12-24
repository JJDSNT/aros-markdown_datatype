# Portable semantic conformance — CommonMark and selected GFM

> Later checkpoint: [logical paragraph display projection](portable-display-paragraph.md)
> adds a width-independent semantic/display map and optional whole-scope
> grapheme analysis. Visual bidi, cross-style shaping and rendering
> integration remain open. The evidence below describes this checkpoint.

Date: 2026-12-18. Scope: R2/R4/R5 portable grammar and regression gate.
No native AROS or full rendering acceptance.

## Inputs and reproducibility

The fixtures are fetched outside Git, with SHA-256 verification, rather
than vendored. The source documents and their CC-BY-SA 4.0 licensing and
attribution are retained unmodified:

- [CommonMark 0.31.2 spec.txt, John MacFarlane](https://github.com/commonmark/commonmark-spec/blob/0.31.2/spec.txt):
  all 652 examples, SHA-256 `257c41ad946f7a1414a499aca402a1aa8fdac3678532266611348c1cf54f4b80`.
- [GFM 0.29 spec.txt](https://github.com/github/cmark-gfm/blob/0.29.0.gfm.13/test/spec.txt),
  cmark-gfm tag 0.29.0.gfm.13: 24 extension examples from the 672-example
  file (its older 648-example CommonMark baseline is not repeated as GFM
  grammar; 0.31.2 is qualified separately).
  SHA-256 `7d8e5814befec287ac116786d81ff14e0adc9b13295b4494649e995408fd871c`.
- [cmark-gfm additional extensions.txt, Yuki Izumi](https://github.com/github/cmark-gfm/blob/0.29.0.gfm.13/test/extensions.txt):
  27 of 30 examples, including table/strikethrough/autolink interoperation,
  excluding three footnote cases (footnotes are an option of their own, off here; with it
  on, every example without a footnote gives the same model).
  SHA-256 `a2a45e98be9fca95f564f927265a0f63beea6cae5369d1cf4bde44caa51b2a3a`.

The [MD4C reference HTML renderer](https://github.com/mity/md4c/tree/7fc1815a5eeba2af7d6120a76202bf59f3b6e6e4/src)
from exactly the same v0.6.0 revision is fetched and hash-verified as a
test-only oracle (MIT license, Martin Mitáš). It is not linked into the
DataType or libamdt, and does not run or display HTML.

```sh
make deps conformance-deps
make test-conformance
```

The runner invokes the actual `amdt-dump` for each source example,
validates source-byte count/root/tree links/preorder/reachability, and
projects the semantic tree to an **in-memory diagnostic HTML-shaped
string** for comparison to the upstream expected output. Percent encoding,
HTML escaping, attribute order and insignificant ASCII prose whitespace
are normalized solely for the comparison; inline code and preformatted
whitespace remain significant. The diagnostic includes raw HTML spans to
compare the parser's handling of grammar, not to interpret/render HTML in
the product. It uses only Python's standard library. This is not an HTML
backend or an independent Markdown parser, nor does it validate native
rendering semantics. The normalizer is tested for rejection of changed
links, text, code whitespace, tags and missing table cells.

The selection rules and exact expected corpus counts are checked, so a
fixture format change cannot silently skip examples. A single upstream
`<IGNORE>` crash-only case must still parse and satisfy structural checks.
All other accepted differences are individually described and fingerprinted
in [conformance-known.json](../tests/conformance-known.json). New, changed
or unexpectedly resolved differences fail the gate; a successful result
requires reviewing/updating the affected entry. For upstream-attributed
differences the MD4C oracle must also reproduce them. A negative test
removing the known entry for GFM #203 correctly failed. Detailed
comparisons are emitted to ignored `build/conformance.json`, not committed.

## Actual results

| Suite | Executed | Projection matches | Crash-only pass | Upstream gaps | Output/profile differences |
| --- | ---: | ---: | ---: | ---: | ---: |
| CommonMark 0.31.2 | 652 | 652 | 0 | 0 | 0 |
| GFM 0.29 extension sections | 24 | 18 | 0 | 5 | 1 |
| Additional cmark-gfm extension examples | 27 | 21 | 1 | 4 | 1 |
| **Total** | **703** | **691** | **1** | **9** | **2** |

CommonMark's complete 0.31.2 *semantic projection* corpus matches under
this diagnostic. GFM does not have full conformance: of 51 selected
extension examples, 39 match, one crash-only example passes, nine examples
have verified MD4C grammar/recognition gaps, and two differ from expected
HTML output/profile. The latter include tag filtering, irrelevant to the
DataType's all-inert raw HTML policy; the extra tagfilter example also
expects older malformed declaration grammar. No unsupported GFM result
is labeled passed, and these counts are examples, not independent bugs.

### Corrected in this checkpoint

GFM escaped pipes inside inline code within table cells: the pinned
MD4C callback preserves the backslash that GFM table syntax requires
removing. Normalize only that escape in the final coalesced inline-code
semantic leaf nested in a table header/cell, before exposing immutable
nodes. Compact the arena tail with checked invariants, cooperative
cancellation and no extra allocation. Original UTF-8 source, ordinary
non-table inline code, fenced code and other backslashes remain intact.
The C regression exercises nested emphasis, accented text, both parser
profiles and unchanged source; GFM official #200 and extension #9/#11
now match. MD4C is unmodified but for its own correction of tabs, which changes none
of these results.

### Remaining GFM work, by priority

1. **Table grammar / prevent content loss (GFM #203, extra #7, #16).**
   Header/delimiter column-count mismatch must not become a truncated
   table. Also recognize a table directly after a preceding multiline
   paragraph without the additional blank line required by MD4C here.
   These require parser-level grammar/source-span decisions; do not
   attempt to reconstruct discarded cells from semantic callbacks. Prefer
   a focused MD4C fix with upstream review, or a separately reviewed
   version upgrade if fixed upstream. Then update the pinned corpus gate.
2. **Permissive autolink recognition (GFM #623/#625/#626/#627, extra #19).**
   Trailing punctuation, parentheses, entity-like suffix, less-than
   delimiter, Unicode paths and hostname underscore cases. Preserve
   semantic literal display and correct target; no automatic URI
   activation until native policy/validation are qualified.
3. **Single-tilde delimiter precedence (extra #18).** Resolve nested tilde
   runs consistently with the selected GFM spec profile.
4. **Inert HTML (GFM #652, extra #22).** Keep raw spans/blocks inert rather
   than emulate an HTML tagfilter. Retain tests of the HTML grammar and
   clarify differences from the older declaration rules.

Reproduce all nine non-profile grammar cases with MD4C's original
reference renderer and the very same flags as our model. This establishes
that the remaining differences originate upstream, not in our semantic
copy, layouts or Cairo drawing. Do not silently rebaseline or broaden
the product's feature promises.

## Regression and native gates

- All 60 focused host groups passed (20 semantic, 18 layout, six
  interaction, six shaping, ten Cairo), in addition to the 703 corpus
  cases. ASan/UBSan passed both groups and conformance locally with leak
  checks disabled due to the recorded host limitation. The GitHub
  Actions portable-core job now runs the suite both normally and under
  sanitizers with leak checking enabled.
- The current render fixture is 620x1102 px, 40 lines, 264 measured spans;
  normal and sanitized PNG SHA-256 match:
  `5042e6ff033f41b7f79c02eefa0e61b079ceeaaddcba861d59e14bb0323cf3dc`.
- Unicode itemization/bidi/fallback, source offsets, interactive
  clipboard integration, native descriptor/class, bitmap bridge,
  hosted x86-64 and real big-endian m68k, Cairo mutex and Pixman TLS
  remain independent open gates. No native gate is marked complete.

See the [navigation checkpoint](portable-navigation.md) for subsequent
fixture and regression evidence; the above dimensions/hash are historical.
