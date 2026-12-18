# libunibreak 8.0.1: measured upgrade candidate

> Follow-up: [combined Unicode 17 candidate](portable-sheenbidi-candidate.md)
> now independently qualifies the SheenBidi 3.0.0 provider and integrates
> it with this version. After the combined CI passed, both Unicode 17
> pins became the optional build defaults.

Date: 2026-12-18. Host qualification and optional build only.
The historical 6.1 pin was the default at this checkpoint; the language-neutral
runtime policy remains the default after promotion to 8.0.1.
No modification to upstream libunibreak, Cairo, Pixman or AROS ports.

## Why 8.0.1, rather than 7.0 or 8.0

The [upstream releases](https://github.com/adah1972/libunibreak/releases)
identify 7.0 as a refinement of the Unicode 15 line algorithm. The
subsequent 8.0 release updates both line breaking and grapheme breaking
to Unicode 17 and adds the newer Brahmic, quotation and hyphen rules.
The 8.0.1 maintenance release also fixes an out-of-bounds write in some
quotation/decimal sequences and empty/incomplete-input handling. That
makes 8.0.1 a better candidate than 8.0; this is not evidence that the
same defect exists in 6.1. No upstream patches are needed for our build.

The exact revision of
[8.0.1](https://github.com/adah1972/libunibreak/tree/ff24f284a567a006c183b3507b6c650d6ec68b94)
is `ff24f284a567a006c183b3507b6c650d6ec68b94`. There are 25 pinned
files (the existing set plus linebreak auxiliary data and the candidate's
LineBreakTest). The candidate files were fetched using that full
revision, verified against their Git blob hashes, and SHA-256 pinned
in `tools/fetch_unibreak.py`. The 17.0 test corpora are the exact
upstream copies (original Unicode data headers retained):

- LineBreakTest-17.0.0: 3,166,819 bytes, SHA-256
  `e69884e0dde6a8724873f885d68c52dc14518abf9ae4ca9e2283b8773db3b752`.
- GraphemeBreakTest-17.0.0: SHA-256
  `e2d134d2c52919bace503ebb6a551c1855fe1a1faec18478c78fff254a1793ec`.

The same eight C99 translation units compile and link with AMDT; the
new auxiliary data file is included internally by linebreak.c, not
compiled independently. The public UTF-8 APIs and status codes we use
are compatible. Removed upstream incremental/internal APIs are not
called by AMDT. Both pinned line/grapheme initializers are empty.
The licence remains zlib/libpng with the Unicode data terms. No new
runtime dependency or resident library is needed for this candidate.

## Compare apples to apples (same Unicode 15.1 corpus)

| Measurement | 6.1 | 8.0.1 |
| --- | ---: | ---: |
| Raw default matching cases | 9,534/10,274 | 10,135/10,274 |
| Raw default differing boundaries | 771 | 155 |
| Raw strict-CJ matching cases | 9,638/10,274 | 10,239/10,274 |
| Raw strict-CJ differing boundaries | 652 | 36 |
| AMDT grapheme-safe matching cases | 9,685/10,274 | 10,139/10,274 |
| AMDT grapheme-safe differing boundaries | 618 | 151 |

With the current language-neutral option, 632 previously different
boundaries now match, 139 remain different, and 16 new differences
appear relative to *the old* corpus: net 616 fewer (79.9%). This is not
a claim that the 16 are new provider bugs. They cluster in ten word-initial
hyphen cases, four Balinese digit/price or percent combinations, one
space before decimal and one Hebrew hyphen case. They are consistent
with newer rules/property classifications, and need not reproduce
obsolete 15.1 behavior. The exact lists are tracked independently,
not used to replace the baseline for 6.1.

The strict CJ probe fixes 119 of the candidate's differences vs 15.1;
36 historical differences remain. Both providers suppress 696 official
line opportunities inside graphemes in this corpus, intentionally.
The grapheme-safe profile compares against the expected line markers
intersected with the active grapheme map.

## Candidate against its own Unicode version

| Unicode 17.0 test | Result |
| --- | ---: |
| Raw line, language-neutral (the current AMDT policy) | 19,196/19,338 cases |
| Raw line, strict CJ (diagnostic only) | **19,338/19,338 cases** |
| Extended grapheme clusters | **766/766 cases** |
| AMDT grapheme-safe line profile, language-neutral | 19,196/19,338 cases |

41,149 internal scalar boundaries and 12,639 opportunities were examined.
The 157 raw language-neutral differences all disappear under strict CJ
(142 cases; no new differences). The corpus rule tally is 141 at rule
21.04, twelve at 16.0 and four at 999.0. There are also 1,388 expected
opportunities deliberately suppressed inside extended graphemes.
These intentional policies are not counted as grapheme-safe profile
errors. Strict CJ is *not* globally enabled in production. The strict
test uses the full corpus and requires zero differences; the default
path has its own exact mismatch list.

Against the historical 15.1 grapheme file, the candidate matches
1,186/1,187 cases. The sole exact difference is line 1199, byte 5,
after the ZWJ in U+2701 ZWJ U+2701: the old generated emoji data lists
U+2690..U+2705 as Extended_Pictographic, while the new table no longer
contains U+2701 (U+2702 is still included). This is a version-specific
change, not a blanket exemption for grapheme regressions. The test
rejects any additional mismatch or disappearance of this expected one.

The bidi provider remains SheenBidi 2.7 / Unicode 15.1. Both of its
15.1 corpora still pass, but this does not establish a coherent Unicode
17 text stack; newer script/bidi/itemization properties may be treated
differently by SheenBidi, HarfBuzz or the native charset provider.
Qualify that compatibility before changing the default.

## Host integration and cost

- The full normal portable, conformance, shaping, Cairo, bidi page,
  viewer, code, selection/navigation and optional mixed-script tests
  passed with 8.0.1. Markdown remains 691/703 matched, one crash-only
  pass and 11 known differences, with zero regressions.
- The corresponding candidate optional rendering/Unicode/bidi tests
  passed under ASan/UBSan. Line corpus outputs now use exact-size
  allocations for the raw, strict, grapheme and adapter maps, helping
  ASan detect an out-of-span deferred write. Both provider versions
  pass their exact-size line gates. Local leaks remain disabled; CI
  retains leak checking.
- All seven bidi PNG fixtures and the existing Markdown demonstration
  PNG are byte-identical between 6.1 and 8.0.1 in the local host build.
  CI also checks those eight comparisons, while preserving previous
  default artifacts. This is fixture coverage, not universal visual
  equivalence (the new line rules must change behavior for some inputs).
- Sum of `size` text/data/BSS of the eight optimized x86-64 provider
  objects: 108,382 bytes (6.1), 125,331 bytes (8.0.1; +16,949, +15.6%).
  This is object size, not linked/native footprint, per-task heap or
  a latency benchmark. Native cost and concurrency still need testing.
- A build directory already marked for one provider rejects the other
  revision; an unmarked directory containing existing Unicode objects
  is not accepted for the candidate. Default `make test` continues to
  require neither provider.

The previous conformance commit's workflow 50385177318 succeeded;
the candidate workflow runs both pins (normal and sanitizer), not a
replacement of the historical gate.

## Reproduction

```sh
make deps bidi-deps unicode-deps unicode-corpus-deps
make BUILD=build/unicode8 SHEENBIDI_VERSION=2.7 UNIBREAK_VERSION=8.0.1 UNICODE_BREAKS=1 \
  test-unicode-conformance test-itemize test-cairo render-demo \
  test-bidi-shape test-bidi-wrap test-bidi-geometry test-bidi-page \
  test-bidi-literal test-bidi-viewer
```

If only the host conformance adapters are needed, omit the renderer
targets and the host Cairo/HarfBuzz prerequisites. Use separate
`BUILD` directories for both revisions; offline/cached files are
accepted only if all pinned hashes match. Candidate report mode uses
the relevant corpus argument plus `--report --candidate-15.1` or
`--report --candidate-17` and does not rewrite a baseline.

## Recommendation and remaining gates

8.0.1 is now the default optional segmentation pin, after the
combined Unicode 17 host qualification. This is not native qualification.
Before native acceptance:

1. Choose a coherent Unicode version/profile for line segmentation,
   graphemes, bidi, script properties and font fallback (evaluate the
   available SheenBidi/HarfBuzz versions and native charset facilities).
2. Decide language/tailoring policy at document/scope level. The full
   strict-CJ test demonstrates algorithm capability; it does not justify
   changing line wrapping globally for all user documents. Add actual
   CJK, Indic, number, hyphen and quotation page fixtures for new rules.
3. Qualify allocation failures, performance, per-task safety, native
   hosted x86-64 / big-endian m68k compilation and memory limits.
   Preserve the ability to select 6.1 or disable segmentation until the
   native gates pass. No change to the independent Cairo mutex/Pixman TLS
   plan, DataTypes/BOOPSI, clipboard or external navigation acceptance.
