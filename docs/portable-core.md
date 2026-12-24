# Portable Markdown core — first implementation checkpoint

Date: 2026-12-18. Scope: host-only C99 parser/document model and test harness.
No AROS binary, descriptor, resident library, layout engine, or renderer has
been built in this checkpoint. It is an implementation contribution to the
portable part of R2/R5, not acceptance of a native gate.

## Build

On Linux with a C99 compiler, make and Python 3:

```sh
make deps
make test
make sanitize
printf '# Ação **forte**\n' | build/amdt-dump --gfm -
```

The fetch command downloads five files of MD4C v0.6.0 (one is then patched: [X5](upstream-contributions.md#md4c-tabs-measured-x5)) from the
exact release commit `7fc1815a5eeba2af7d6120a76202bf59f3b6e6e4` and verifies
every SHA-256 against `tools/fetch_md4c.py`. The four source/header files and
upstream MIT license remain in the ignored dependency directory. The original
code's project license is still an open decision; this checkpoint does not
select one or relicense MD4C. Keep upstream notices with any distribution.

For an offline build, put the exact files (including LICENSE.md) in a local
directory and use `make MD4C_DIR=/path/to/files test`. The hash check rejects
modified files. `make all` produces `build/libamdt.a` and the host-only JSON
diagnostic. Build just the archive with `make build/libamdt.a`; CC, AR,
CFLAGS, LDFLAGS, BUILD, and MD4C_DIR are configurable for later target
integration. AROS cross-compilation and compiler-runtime contracts are not
qualified.

## Document contract

`include/amdt.h` is a provisional internal C interface, not an AROS library ABI.
An amdt_document owns the original byte buffer, contiguous node array and
explicit-length UTF-8 string arena. After successful parsing these are immutable;
views are valid until amdt_free(). Index 0 is the document root; parent, first
child and next sibling indices express tree order. AMDT_NONE is the absent-index
sentinel. No parser callback pointers escape into the published model.

```c
amdt_document *doc = NULL;
amdt_options opt;
amdt_options_init(&opt);
opt.gfm = 1;
amdt_status rc = amdt_parse(buffer, buffer_size, &opt, &doc);
if (rc == AMDT_OK) {
    const amdt_node *root = amdt_get_node(doc, 0);
    /* Traverse root->first_child / next_sibling and inspect amdt_string(). */
    (void)root;
    amdt_free(doc);
}
```

The model supports headings (including setext), paragraphs, quotes, ordered and
unordered nested lists with tightness and markers, rules, code blocks/fences
and info/language, emphasis/strong, inline code, links (including references)
with decoded target/title, image alternatives as nested spans, text and distinct
soft/hard breaks. With explicit GFM flags it also represents tables with
column/row metadata and cell alignment, task state with source byte offset,
strikethrough and permissive autolinks. It deliberately does not enable MD4C's
broader GitHub convenience dialect (admonitions etc.); footnotes are an option of
their own.

UTF-8 is validated strictly (overlong encodings, surrogate codepoints, truncated
sequences and scalars above U+10FFFF are rejected). The original source is
kept byte-for-byte, including an initial BOM and embedded NUL; the parser skips
the initial BOM, and substitutes U+FFFD for parsed NUL. Named entities use the
pinned upstream entity table including two-scalar entries; numeric references
are decoded with checked arithmetic, invalid scalar values become U+FFFD, and
unknown named references are retained as text. Adjacent same-kind leaves may
coalesce within one parent; style spans and break nodes are never flattened
across boundaries. The string arena stores offsets/lengths, not NUL-terminated
strings or persistent machine pointers. The original source mapping beyond
the task marker is **not implemented**: transformed entities and callback text
cannot safely be reverse-mapped from pointer subtraction. Exact source ranges remain unimplemented. The later
[interaction checkpoint](portable-interaction.md) adds logical semantic
selection and UTF-8 extraction; native clipboard integration is still open.

**Security profile:** preserve CommonMark raw HTML grammar and carry raw HTML
as inert HTML_BLOCK/HTML_TEXT nodes, rather than parse/reinterpret it as markup.
This chooses the inert-text alternative from research 0001; no network fetch,
browser, shell, automatic link activation or image load is implemented. Any
future renderer must display it as literal text or deliberately omit it; link
and image target strings are untrusted data, not permission to open resources.

The defaults cap input at 4 MiB, model nodes at 100,000, container nesting at
128 and decoded strings at 8 MiB. Growth uses checked sizes, the model is
published only on success, and cancellation is cooperative (at validation
intervals and callbacks). A custom allocator supports deterministic
model allocation failures and later native memory ownership. MD4C internal
allocations are not intercepted; the limits bound the model, not every parser
allocation or execution interval. A parser failure returns a separate error;
no arbitrary input size, full memory bound or instantaneous cancellation is
claimed. Distinct documents share no mutable model state, but concurrent
native runtime behavior is not yet tested.

## Evidence

Linux x86-64, GCC 14.2, C99 with warnings-as-errors for project code:
- Verified all five dependency files bit-for-bit against pinned Git blobs and
  SHA-256. No vendored parser or generated binary in git.
- `make test`: 17 semantic/robustness groups passed. This includes tree
  invariants, representative CommonMark/GFM scenarios, UTF-8 and BOM, source
  ownership, resource limits, cancellation, eight model allocation failure
  points with zero outstanding model allocations, separate documents and a
  deterministic 500-input ASCII stress corpus.
- Host CLI: structured JSON and malformed-input failure checks passed.
- `ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1 make sanitize`:
  passed. Local LeakSanitizer fails to initialize under this instrumented
  host (ptrace restriction); its absence is not a leak-free guarantee.
  The CI workflow runs the normal tests and attempts ASan/UBSan/LeakSanitizer
  on a hosted runner, separately from SDK/AROS qualification.

These initial focused tests were not the entire CommonMark/GFM suite.
The later [conformance checkpoint](portable-conformance.md) exercises all
652 CommonMark 0.31.2 cases and selected GFM extension corpora, with
reviewed differences. Neither checkpoint proves big-endian correctness on
real hardware. The source uses explicit UTF-8 byte operations and native in-memory
indices (no binary serialization), but m68k and AROS hosted still need
compiler/runtime and endian qualification.

## Next gates

1. The [headless portable layout checkpoint](portable-layout.md) now provides
   measured-unit reflow and semantic fragment hit testing. Real font metrics,
   grapheme segmentation, shaping/bidi, native pixel rendering and full
   source mapping remain open.
2. The [conformance checkpoint](portable-conformance.md) adds pinned suite
   coverage; close the recorded GFM gaps, add source-to-display mapping,
   bounds/robustness and cross-architecture tests.
3. When the native SDK is accessible, qualify R1 descriptor/BOOPSI integration
   and R2 MultiView, then run C1a–C1c for Cairo/Pixman before enabling the
   concurrent rich backend. No dependency on another consumer project.
