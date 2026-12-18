# Complementary Unicode conformance and line-break audit

> Follow-up: [libunibreak 8.0.1 candidate audit](portable-unibreak-candidate.md)
> compares both versions with the same 15.1 corpus and the candidate with
> Unicode 17. The 6.1 baseline below remains an exact historical gate;
> the later [combined qualification](portable-sheenbidi-candidate.md)
> is the default optional Unicode profile.

Date: 2026-12-18. Host-only checkpoint. No production dependency, adapter
behavior or upstream port changed. This closes the class-corpus test task,
not native Unicode acceptance or full UAX #14 conformance.

## Bidi resolution: both Unicode 15.1 corpora

The pinned SheenBidi 2.7 provider (`e667eb3a63ee704194f8d94834d8e12b18db5b21`)
and AMDT paragraph/line adapter now pass:

| Unicode 15.1 corpus | Cases matched | Scope |
| --- | ---: | --- |
| BidiCharacterTest | 91,707 / 91,707 | Real Unicode scalars, paragraph directions including auto, paired brackets, resolved levels and L1/L2 visual ordering |
| BidiTest | 770,241 / 770,241 | 490,846 input rows expanded for every indicated auto-LTR/LTR/RTL mode; class combinations, isolates, overrides, explicit embeddings and overflow sequences |
| GraphemeBreakTest | 1,187 / 1,187 | libunibreak 15.1 extended grapheme boundaries in UTF-8 |

Both bidi corpora go through the same production paragraph builder and
visual line-run adapter, not just the provider's internal test routine.
The 23 class representatives are checked against the provider's public
bidi-type query, avoiding bracket pairs (as the class corpus requires).
The harness tests removal of X9 characters, levels of retained scalars
and left-to-right visual index order. Explicit paragraph base levels
are checked; auto base levels are not separately specified in the class
corpus (they are checked in BidiCharacterTest). BidiTest supplies single
paragraph/single line sequences; L3/L4 shaping/mirroring behavior and
wrapped paragraphs have separate host tests. This is not proof of every
possible character, font, multi-line interaction or native task lifecycle.

## UAX #14: measure the provider and document profile separately

The pinned libunibreak 6.1 source revision
`304585d8e2d63187507368d612c3d5fff1486368` uses Unicode **15.0**
line data (`linebreakdata.c` header directly identifies LineBreak-15.0.0),
but Unicode **15.1** grapheme data. We deliberately measure against the
same 15.1 version as the bidi and grapheme qualification. The official
LineBreakTest also uses its documented number-rule tailoring. Thus these
are differences against a specific version/profile, not automatically
771 upstream defects.

| LineBreakTest 15.1 path | Exact case matches | Differing internal scalar boundaries |
| --- | ---: | ---: |
| Raw libunibreak (`lang=NULL`, historical pin) | 9,534 / 10,274 | 771 (740 cases) |
| Diagnostic raw libunibreak (`lang="-strict"`) | 9,638 / 10,274 | 652 (636 cases) |
| AMDT grapheme-safe profile vs corpus intersected with provider graphemes | 9,685 / 10,274 | 618 (589 cases) |

There are 22,476 internal scalar boundaries and 6,864 expected internal
break opportunities. The profile intentionally suppresses 696 official
opportunities inside extended graphemes; these are **not** counted as
profile errors. The test compares the actual adapter's flags against
the raw line and grapheme maps byte-for-byte, including soft vs mandatory,
UTF-8 interior bytes, and end-of-span. Corpus markers indicate whether
a break exists, not whether it is hard or soft; end-of-text (LB3) is
represented by AMDT's separate END flag, not a synthetic soft break.
The provider can report INDETERMINATE for a non-EOL final scalar.

The raw mismatch locations have a checked-in exact baseline
(`tests/linebreak-15.1-known.txt`). Each row is the 1-based file line,
1-based scalar after which the break occurs, expected opportunity (0/1)
and actual opportunity (0/1). The normal test rejects any added,
removed or changed entry, or changes to the strict/profile aggregate
counts. Report-only mode does not mutate the baseline; any intentional
provider/profile change needs an explicit re-audit.

### Localize the differences before considering changes

The corpus supplies a rule identifier for each boundary. A tally of
the default provider's 771 mismatches:

| Corpus rule ID | Boundaries | Diagnostic |
| --- | ---: | --- |
| 999.0 | 453 | Fallback opportunities missing; many new/changed classes, e.g. Balinese AK treated differently by older data |
| 21.03 | 109 | Small kana CJ treated as ID rather than NS (normal vs strict) |
| 15.21 | 104 | Final quotation mark context |
| 15.11 | 82 | Initial quotation mark context |
| 18.0 | 10 | Break after space in quotation/opening punctuation context |
| 16.0 | 8 | Closing punctuation followed by small kana |
| 20.02 | 4 | Contingent break/new-class combinations, e.g. CB + VF |
| 30.22 | 1 | Reserved codepoint followed by emoji modifier |

The class-resolution implementation in pinned `linebreak.c` explicitly
uses CJ→ID by default and CJ→NS for a language string ending in
`-strict`. Using that suffix alone fixes 119 boundary differences with
zero new ones (109 rule 21.03, eight rule 16.0 and two rule 999.0).
This is evidence of a **configuration/tailoring** difference, not cause
to hard-code strict Japanese behavior for every document. The remaining
652 boundaries need analysis against a newer provider aligned with a
single Unicode release, especially new Brahmic classes and quotation
rules. Do not patch the AROS graphics ports to address a segmentation
algorithm/data issue; do not change the current renderer default without
checking actual paragraph wrapping, font shaping and native behavior.

## Reproduction and CI

Official sources (Unicode data terms apply; corpora stay out of Git):

- [BidiTest 15.1](https://www.unicode.org/Public/15.1.0/ucd/BidiTest.txt),
  SHA-256 `23413900dddcd2a246440f1f0cf27a3e1e62b3d0aebfa8f44ce241f5950fe956`
- [LineBreakTest 15.1](https://www.unicode.org/Public/15.1.0/ucd/auxiliary/LineBreakTest.txt),
  SHA-256 `ae7af38ceb2d34e8382b43f08abce0835b1d44aba3b98a1d17ea8f5252284376`

```sh
make deps bidi-deps unicode-deps unicode-corpus-deps
make BUILD=build/ucd SHEENBIDI_VERSION=2.7 UNIBREAK_VERSION=6.1 test-unicode-conformance
# Or import from a matching offline Unicode Character Database directory:
make unicode-corpus-deps UCD_SOURCE_DIR=/usr/share/unicode
# Inspect observed raw mismatches without changing the baseline:
build/ucd/test-linebreak build/deps/ucd-15.1/LineBreakTest.txt --report
```

The new fetch tool checks both hashes even on cached/offline inputs and
caps download size. Local tests used the exact offline Unicode 15.1 files;
the download path will be exercised by CI. Both new gates are included
in the appropriate normal and ASan/UBSan GitHub Actions jobs. The
default parser/build is unchanged and requires neither corpus.

Normal host tests and the full optional renderer regressions passed;
the Markdown differential remains 691/703 matched, one crash-only pass,
11 documented differences, zero new regressions; 703 inputs/968 scopes
are still covered by the independent display projection gate.
All four Unicode corpora and focused boundary tests passed their
respective exact-match or known-difference gates under ASan/UBSan.
Local leak detection was disabled as in prior checkpoints; CI retains
leak checks. A changed baseline and a corrupted corpus were both
rejected by negative tests. The previous Unicode literal/source-order
checkpoint's GitHub Actions run 50380845720 completed successfully.

## Remaining work

1. Evaluate a newer libunibreak candidate at a pinned revision against
   its matching UCD line/grapheme corpora and the current 15.1 baseline;
   distinguish version changes, permitted tailoring and real defects.
   Qualify the chosen language/punctuation profile and paragraph wrapping
   including CJK, Indic and quote sequences; never silently rebaseline.
2. Measure allocation failures, peak memory, operation budget and task
   isolation for the bidi and segmentation adapters; review Unicode
   versions, licenses and native charset/utf8proc alternatives.
3. Native hosted x86-64 and big-endian m68k qualification, actual
   DataTypes/BOOPSI, clipboard/openers, and independent Cairo mutex/Pixman
   TLS remain open. No native or release gate is accepted by these host tests.
