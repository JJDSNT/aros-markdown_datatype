# Unicode 17 combined candidate: SheenBidi 3.0.0

Date: 2026-12-18. Host qualification only, independent of other projects.
At this checkpoint the historical defaults were unchanged. After
[CI 50395043843](https://github.com/JJDSNT/aros-markdown_datatype/actions/runs/50395043843)
passed both jobs, the project promoted this exact combination to the
default optional Unicode pins. Native acceptance remains separate.

## Version selection

SheenBidi [v3.0.0](https://github.com/Tehreer/SheenBidi/tree/cfe430e7375a7845b679adae9d51dac6deaa8858)
pins Unicode 17 data and matches the independently qualified
[libunibreak 8.0.1 candidate](portable-unibreak-candidate.md). Version
2.8 targets Unicode 16; inspection of v3.1.0
(`ad1e91b4fc0f70480bd817931c05699837b1b7fb`) shows test files
identified as Unicode 18. Do not use that data to claim Unicode 17
alignment. Pin 3.0.0 and backport only the specific upstream fix below.
HarfBuzz's built-in property version, font coverage, native charset and
other script/category/mirroring tables still need independent qualification.

The pristine candidate is `cfe430e7375a7845b679adae9d51dac6deaa8858`.
All 104 required source, header, corpus, licence/metadata files are
pinned by SHA-256 in `tools/fetch_sheenbidi.py`; Git blob hashes were
verified against that revision prior to pinning. Both builds use C99,
the upstream unity translation unit, and the existing adapter API.
3.0.0 reorganizes the source/header directories; the optional
experimental text editing API remains off. Source/Unicode licensing
notices are preserved (Apache-2.0 and Unicode data terms).

## Conformance and the previously unmeasured property gap

| Test | 2.7 / Unicode 15.1 | Patched 3.0.0 / Unicode 17 |
| --- | ---: | ---: |
| BidiCharacterTest | 91,707/91,707 | 91,707/91,707 |
| BidiTest expanded cases | 770,241/770,241 | 770,241/770,241 |
| Bidi_Class (entire scalar space) | 1,109,595/1,112,064 | 1,112,064/1,112,064 |

The candidate also passes the historical 15.1 sequence files. The two
versions' sequence corpora have the same semantic test rows (header
and comment changes); they should not be presented as twice as many
distinct cases. That is why we added a *separate full property audit*.

The new test parses DerivedBidiClass, applying the ordered `@missing`
ranges followed by explicit ranges, then checks every Unicode scalar
(excluding surrogate code points) against SBCodepointGetBidiType.
It independently establishes that 916 scalar properties differ between
the 15.1 and 17 reference data. The old 2.7 provider returns L instead
of expected R, AL or ET for **2,469** default-only scalars (120 ranges,
zero explicit-range mismatches). E.g. U+0590, an unassigned Hebrew
block position, should default to R. These are missing default
classifications, not failures in the previously tested assigned
character cases. The exact range snapshot in
`tests/bidi-properties-2.7-known.txt` keeps the historical build
reproducible; no new or removed differences are silently accepted.
3.0.0 has zero property mismatches vs its matching 17 corpus.

## Required upstream OOM fix, isolated from the pristine dependency

The new allocator API enabled deterministic failure injection into
allocations by AMDT's provider. Pristine 3.0.0 crashed at the third
injected provider allocation, in paragraph resolution cleanup. With
ASan/UBSan the stack identified `FinalizeParagraph -> SBAlgorithmRelease
-> ObjectRelease`, which accessed an uninitialized algorithm reference.
This was independently identified and already corrected upstream:
[commit 67b6f9d1489fb9222a9f46bba12649d4e7e3bfef (#61)](https://github.com/Tehreer/SheenBidi/commit/67b6f9d1489fb9222a9f46bba12649d4e7e3bfef).

The one-line upstream change initializes `paragraph->_algorithm = NULL`
in AllocateParagraph. AMDT's candidate build applies only that exact
backport to an isolated generated include override, with original
and patched file hashes checked by `tools/prepare_sheenbidi3.py`. The
download remains unmodified; the old provider and runtime adapter
are untouched. This is not a new upstream submission or an AROS-only
algorithm patch. The source file's Apache-2.0 header remains intact.

A standalone test changes the provider's global allocator only
within the isolated test process, and restores it after all provider
objects are released. It verifies failure propagation through the
existing AMDT build and line paths in a mixed two-paragraph fixture.
After the fix: **9/9 injected allocation positions return clean OOM,
zero outstanding allocated blocks, successful retry** (normal and
ASan/UBSan). No global allocator replacement in production. This
does not cover every AMDT/system allocator or arbitrary OOM sequence.

## Important native portability and memory decision

SheenBidi 3 introduces an allocator with an optional process-global
pool of three 8 KiB scratch buffers, an atomic stack, once initialization
and task/thread-local scratch-buffer ownership. That is a new native
qualification dependency. The host also passes the bidi corpora with
scratch enabled, but we choose the documented
`SB_CONFIG_DISABLE_SCRATCH_MEMORY` switch for the candidate: temporary
allocations fall back to the heap and no compiler TLS symbol remains
in the optimized host object. Atomic reference counting and the
global default allocator pointer still exist; do not enable the
unsafe non-atomic fallback. Qualify these operations on each AROS
architecture, lifecycle with expunge/reopen, independent tasks and
concurrent objects before enabling/claiming native safety. The new
scratch pool remains a future performance option, not a prerequisite.

| x86-64 optimized provider object (text+data+BSS) | Bytes |
| --- | ---: |
| SheenBidi 2.7 | 77,762 |
| 3.0.0 with upstream scratch default (diagnostic) | 108,008 |
| 3.0.0 backport, scratch disabled | 82,856 |

The chosen candidate adds 5,094 bytes (6.6%) vs 2.7, and avoids
25,152 bytes of object footprint vs its scratch-enabled build.
These are host object sums, not native resident memory or throughput.

## Combined qualification

The selectable pair passes the full local normal portable/semantic
and renderer suite, 17 line/grapheme and bidi corpora, and the
same optional renderer and Unicode tests under ASan/UBSan. The raw
line provider remains language-neutral by default (19,196/19,338
Unicode 17 cases); the strict CJ diagnostic still passes
19,338/19,338 and the grapheme corpus 766/766. The Markdown oracle
remains 691/703 matches, one crash-only pass, 11 tracked differences
and zero regressions. All eight normal reference PNGs are byte-identical
to the previous 8.0.1 + SheenBidi 2.7 candidate; prior work also
compared them to the original pair. Local leak checking remains
disabled; CI includes leak checking. The previous libunibreak candidate
workflow 50386584322 completed successfully.

```sh
make deps bidi-deps unicode-deps unicode-corpus-deps
make BUILD=build/unicode17 UNICODE_BREAKS=1 \
  test-unicode-conformance test-itemize test-cairo render-demo \
  test-bidi-shape test-bidi-wrap test-bidi-geometry test-bidi-page \
  test-bidi-literal test-bidi-viewer
```

Both provider selections are guarded by build-directory markers;
mixed or unmarked pre-upgrade objects are rejected. Use a fresh build
directory or clean before switching pins. The optional Unicode default
does not change the core-only build or require the scratch/TLS pool.
GitHub Actions qualifies both historical pins, the prior libunibreak
candidate and this combined candidate (including properties and OOM).
The normal images are compared exactly; after default promotion the
Unicode 17 images are published as the established artifacts.

## Default promotion verification

A fresh local build without either version override verified markers
`3.0.0` and `8.0.1`, passed core/Markdown, Unicode conformance, itemization,
OpenType and all renderer/viewer tests. A separate fresh explicit
2.7/6.1 build passed the historical gates and renderer tests. All eight
PNG fixtures were byte-identical across the default, historical and
intermediate 2.7/8.0.1 builds. The default optional suite also passed in
a fresh ASan/UBSan build (local leak detection disabled; CI retains it).
Both standalone dependency fetchers accepted the default pinned caches
without version arguments. Negative checks rejected old unmarked bidi
objects and an attempt to use 6.1 with an 8.0.1 build marker. No corpus
baseline or language tailoring was changed.

## Next gates

Use this combined default for native evaluation, without claiming
native acceptance. Align remaining script/general category/mirroring and
font/shaping properties; explicit language policy and actual new-rule
fixtures; native x86-64/m68k atomic, allocation, memory, task and
endian qualifications; native DataTypes/BOOPSI integration. Cairo
mutex and Pixman TLS remain separate gates. No actual AROS
runtime qualification was performed in this checkpoint.
