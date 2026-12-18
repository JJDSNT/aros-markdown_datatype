# AROS Markdown DataType

Research and development of a native, read-only `markdown.datatype` for AROS. Its purpose is to make Markdown documents available to MultiView and other DataTypes clients through `datatypes.library`, without a browser, temporary HTML files, or an external viewer.

This is an independent contribution to the native AROS document infrastructure.

## Status

Portable core implementation began — **no AROS binary or installed DataType exists in this repository yet.**

The first source audit identified the existing AROS HTML and AmigaGuide DataTypes, fixed-font restrictions in the text superclass, and UTF-8 detection and rendering constraints. A Linux host smoke probe of MD4C v0.6.0 has validated the event-oriented parser approach, but AROS runtime qualification is still pending.

- [Research report and initial roadmap](docs/research/0001-native-markdown-datatype.md)
- [Reproducible MD4C callback probe](research/probes/md4c_callbacks.c)
- [Cairo, charset.library and Unicode rendering research](docs/research/0002-cairo-charset-unicode.md)
- [Reproducible Cairo pixel/shaping probe](research/probes/cairo_unicode.py)
- [Pixman TLS and resident-library concurrency research](docs/research/0003-pixman-tls-concurrency.md)

The second audit confirms an existing static Cairo port in AROS contrib, native charset/Unicode tables, FreeType/Fontconfig and a HarfBuzz port. It identifies a native Cairo-to-RastPort bridge and the Cairo port's disabled mutexes as a critical qualification constraint. A Linux host exercise demonstrates the difference between simple UTF-8-to-glyph conversion and true shaping. Cairo is the leading candidate for the rich renderer, pending native linkage, lifecycle, memory, concurrency and endian tests.

## Portable implementation

The initial C99 semantic document model is implemented and exercised on a Linux host. It wraps an exact, hash-verified MD4C v0.6.0 dependency, preserves original UTF-8 bytes, models selected GFM features, and provides bounded parsing, cancellation and a JSON diagnostic. Host tests cover representative syntax and failure paths, with the separate pinned semantic conformance gate below; native qualification is still open.

```sh
make deps
make test
make sanitize
```

See the [portable core contract, test evidence and remaining gates](docs/portable-core.md). The [headless portable layout checkpoint](docs/portable-layout.md) adds measured-unit reflow, logical geometry and semantic hit testing without reparsing. The [optional HarfBuzz/OpenType checkpoint](docs/portable-shaping.md) introduces real-font shaping and conservative measured-span reflow; six host test groups cover Portuguese, ligatures, kerning, Arabic, Indic, CJK and emoji. The default core still does not link HarfBuzz. The [first Cairo image rendering checkpoint](docs/portable-rendering.md) uses the same OpenType face/scale for HarfBuzz and FreeType/Cairo, producing real Markdown pixels, clipping and scrollable viewports. Run `make test-cairo render-demo` for the optional host proof; the generated PNG is a CI artifact. The [GFM table checkpoint](docs/portable-tables.md) now adds real columns, aligned/wrapped cell lines, cell boxes, header/grid rendering and horizontal overflow/scroll, superseding the linear table fallback. The [code checkpoint](docs/portable-code.md) verifies backtick and tilde fences in both parser profiles, adds measured tab stops and horizontal scrolling for long code lines without wrapping. The [interaction checkpoint](docs/portable-interaction.md) adds logical UTF-8 selection and copy, complete code-block extraction, LTR cluster-based visual selection and optional lexical highlighting for C/C++, Java, JavaScript/TypeScript, Python and JSON. The [conformance checkpoint](docs/portable-conformance.md) exercises 703 pinned upstream examples, including 652/652 CommonMark 0.31.2 semantic projection matches, nine verified MD4C GFM grammar gaps and two output/profile differences. Run `make conformance-deps test-conformance` after `make deps`; CI rejects new or changed differences and checks the pinned upstream oracle. The [navigation checkpoint](docs/portable-navigation.md) adds rendered copy icons, exact button/link hit testing, click-versus-drag intent, internal anchor scrolling, and conservative external/relative link routing. The [portable viewer checkpoint](docs/portable-viewer.md) adds a per-document viewport controller, click/drag/cancel handling, clamped scroll, resize-safe selection and bounded intra-document Back/Forward history. The [viewport and Unicode checkpoint](docs/portable-viewport-unicode.md) adds optional page-local vertical ink indexing for scroll redraws (full reference path retained), plus ordered whole-span font fallback for single-script LTR text, including Han and Devanagari. The [Unicode segmentation checkpoint](docs/portable-unicode-segmentation.md) adds an optional pinned libunibreak boundary adapter (1,187/1,187 Unicode 15.1 grapheme cases) and verified single-script Han/Hiragana/Katakana wrapping, without a mandatory new core dependency. Run `make unicode-deps` and `make BUILD=build/unicode UNICODE_BREAKS=1 test-unicode test-cairo`. The [mixed-script LTR checkpoint](docs/portable-mixed-script.md) adds grapheme-safe script ranges and exact multi-face shaping within one semantic span, with real-pixel/selection evidence and guarded mixed Latin/Han/kana reflow. Run `make BUILD=build/unicode UNICODE_BREAKS=1 test-itemize test-cairo` after fetching the optional Unicode dependency. Paragraph-wide visual itemization remains open. The [logical paragraph display checkpoint](docs/portable-display-paragraph.md) adds width-independent semantic/display byte maps for paragraphs, headings, table cells and tight-list groups, plus optional whole-scope Unicode grapheme/line opportunity and selection analysis. All 703 pinned Markdown inputs (968 scopes) match existing layout fragments in a separate differential gate, while visual shaping/layout remain unchanged. The [portable bidi checkpoint](docs/portable-bidi.md) adds a pinned optional SheenBidi 2.7 adapter (Unicode 15.1): paragraph resolution, line-specific visual run ordering and logical UTF-8 mapping. All 91,707 Unicode BidiCharacterTest cases pass in normal and sanitized host builds; run `make bidi-deps` and `make BUILD=build/bidi test-bidi`. The [directed line shaping checkpoint](docs/portable-bidi-shape.md) connects the resolved visual runs, grapheme-aware style/script items, contextual HarfBuzz shaping and a separate Cairo line raster proof, with 7 focused host groups covering mixed Hebrew/Arabic/Latin and numbers, mirrored punctuation, Arabic joining across a link, fallback, logical mapping and actual pixels. Run `make BUILD=build/bidi-shape test-bidi-shape` after fetching both optional Unicode dependencies. CI uploads `markdown-bidi-line-preview`. The [bounded Unicode line fitting checkpoint](docs/portable-bidi-wrap.md) adds exact candidate shaping, grapheme-safe Unicode wrapping with logical consumed gaps/mandatory separators, overflow, cancellation/work budgets and a separate wrapped-scope Cairo proof (7 new groups). Run `make BUILD=build/bidi-shape test-bidi-wrap`; CI uploads `markdown-bidi-wrap-preview`. The [bidirectional interaction geometry checkpoint](docs/portable-bidi-geometry.md) adds retained one-scope visual cluster/caret geometry (including dual affinity), disjoint selection highlighting, logical copy, exact link hits and repeated Cairo raster (6 new groups). Run `make BUILD=build/bidi-shape test-bidi-geometry`; CI uploads `markdown-bidi-selection-preview`. The complementary class/line-break corpora, integration into whole-document layout, actual bidi viewer gestures/navigation and native qualification remain outstanding. Native pointer/menu/clipboard binding, authorization, actual external/relative link opening and cross-document history remain pending. The [remaining implementation and native acceptance checklist](docs/native-next.md) consolidates the open work against the original R0–R6 and independent Cairo/Pixman gates. Full Unicode visual layout, the native bitmap bridge, native rendering and the DataTypes adapter remain pending. The workflow tests the core and an independent optional host-shaping/rendering job.

## Planned graphics-port hardening

- Enable Cairo mutex support on AROS (native Exec backend is the leading candidate).
- Enable actual task-local storage (TLS) in Pixman and safely initialize its global dispatch chain; see the [P0–P5 qualification plan](docs/research/0003-pixman-tls-concurrency.md#5-qualification-plan-c1b-decomposition).
- Qualify both independently and together on hosted x86-64 and big-endian m68k. Preserve the serialized-rendering proof/fallback until the integrated stack passes native concurrency and lifecycle tests.

See the [port hardening roadmap and acceptance gates](docs/research/0002-cairo-charset-unicode.md#8-graphics-port-hardening-roadmap). These are planned enhancements to historically disabled features, not completed ports; the initial datatype proof can proceed without them.

## Proposed direction

- Native BOOPSI DataType and installable file descriptor.
- Use a pinned portable C parser (MD4C v0.6.0 is used in the host implementation; native qualification is pending).
- Separate the input, semantic document model, layout, rendering and DataType integration.
- Target CommonMark 0.31.2, then explicitly selected GFM extensions; distinguish parsing correctness from visual support.
- Preserve UTF-8 source, with a defined rendering fallback where the native graphics stack cannot display a glyph.
- Support little- and big-endian targets, initially AROS hosted x86-64 and m68k.
- Reuse native AROS Unicode facilities (`charset.library` for character tables/codepages and `utf8proc.library` for UTF-8/grapheme operations where appropriate); preserve source UTF-8.
- Evaluate Cairo for rich rendering, HarfBuzz for glyph shaping and a bounded native fallback; retain a portable semantic/layout model. Do not introduce a core-to-contrib dependency or new shared library without qualification and upstream agreement.

Architecture and license choices remain provisional until the first native qualification gates. No other AROS project is a prerequisite.
