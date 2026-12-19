# Research 0001 — A native Markdown DataType for AROS

Date: 2026-12-18  
Status: source audit and host parser smoke probe; architecture proposals, not native implementation or qualification.

Follow-up: [Research 0002 — Cairo, charset.library and Unicode text rendering](0002-cairo-charset-unicode.md) expands R3/R5 with C1–C5 qualification gates and identifies Cairo as the leading *rich* renderer candidate. This does not replace the initial line-list proof or mark any native gate complete.

## 1. Scope

Deliver a genuine native `markdown.datatype` recognized by the AROS DataTypes system. It should be usable in MultiView and any suitable DataTypes consumer. First target: read-only documents, with correct scrolling/resizing and selection/copy. No browser, HTML temporary file, separate application, network requirement or relationship to Sapience.

Baseline: AROS upstream [61f992d572edb158001a1d665872ce19d2a39ea8](https://github.com/aros-development-team/AROS/commit/61f992d572edb158001a1d665872ce19d2a39ea8). Its datatype class and descriptor directories contain no Markdown entry. Searches for an existing MD4C/CMARK port in AROS and contrib found no relevant parser; search results are not proof of absence in all third-party packages.

## 2. What the existing AROS implementation establishes

| Component | Observed evidence | Implication |
|---|---|---|
| [ascii.datatype](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/workbench/classes/datatypes/ascii/asciiclass.c) and [class configuration](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/workbench/classes/datatypes/ascii/ascii.conf) | Subclass of `TEXTDTCLASS`; acquires `TDTA_Buffer`, length, font, line list and domain; asynchronous layout, object lock, pooled line allocation | Working integration pattern, not a Markdown parser. |
| [html.datatype design notes](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/workbench/classes/datatypes/html/readme.txt) and [class](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/workbench/classes/datatypes/html/htmlclass.c) | Parser, segment stream, layout engine and text superclass; parse once, layout on width change | Strong precedent for separation of concerns. The older implementation is limited, so avoid depending on HTML conversion or reusing it blindly. |
| [HTML layout](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/workbench/classes/datatypes/html/layout.c) and [configuration](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/workbench/classes/datatypes/html/html.conf) | Basic word wrapping and soft styles; image and ruler placeholders; class is a text subclass | It is not a complete rich-text renderer. |
| [Text class contract](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/compiler/include/datatypes/textclass.h) and [implementation](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/workbench/classes/datatypes/text/textclass.c#L450-L755) | Line segments expose offsets, width, height, pen, style and link/object flags; DrawText uses one font and a constant vertical step; LNF_LF advances rows. It does not use arbitrary per-run font/height in normal rendering. Coordinates in struct Line are UWORD. | A text subclass is viable for basic styled text, but mixed font sizes, inline images, true table layout and large pixel-coordinate ranges are not automatically solved. |
| [Text hit-testing](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/workbench/classes/datatypes/text/textclass.c#L1163-L1208), [copy](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/workbench/classes/datatypes/text/textclass.c#L1809-L1846) | Hit-testing operates on line numbers and TextFit; copy has its own line-selection logic | Replacing only GM_RENDER with a variable-height renderer would leave incompatible selection/hit-testing/scrolling assumptions. |
| [AmigaGuide node class](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/workbench/classes/datatypes/amigaguide/nodeclass.c#L1710-L1742) and [container](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/workbench/classes/datatypes/amigaguide/amigaguideclass.c) | Node class inherits text.datatype; outer class implements input, render, navigation, layout and trigger methods; node parser uses LNF_LINK and ln_Data | Useful interaction and composition reference; link semantics and lifetimes need a separate Markdown policy. |
| [MultiView](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/workbench/utilities/MultiView/main.c#L880-L1100) | Calls NewDTObject, discovers supported methods, enables text word wrap specifically for GID_TEXT | Do not special-case Markdown in MultiView. Test standard method/attribute contract and advertise only actually implemented capabilities. |
| [NewDTObjectA](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/workbench/libs/datatypes/newdtobjecta.c#L274-L316) | Uses descriptor BaseName to open datatypes/<name>.datatype, obtains class engine, instantiates object | Package both class and descriptor; no file association alone. |

Text-class link decoration is conditional in the implementation; do not assume setting LNF_LINK alone will provide clickable links in AROS. Confirm actual build flags and behavior. For a subclass, ownership of source buffer, semantic allocations and TDTA_LineList must be explicit. The superclass appends a newline sentinel rather than a NUL to its file buffer ([LoadText](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/workbench/classes/datatypes/text/textclass.c#L319-L354)); use explicit lengths, not strlen. Use IPTR for tag/pointer transport, checked arithmetic and native AROS memory pools only according to ownership rules.

## 3. Recognition and UTF-8: two distinct architectural issues

### 3.1 Recognition before opening the class

Markdown has no reliable magic number. Start with a case-insensitive extension pattern (candidate: #?.(md|markdown), possibly .mdown later). Never classify every plain text file as Markdown. Extensionless documents such as README need explicit selection or an intentional opt-in rule, not broad content guessing.

The existing [HTML descriptor](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/workbench/devs/datatypes/HTML.dtd) and [Python descriptor](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/workbench/devs/datatypes/Python.dtd) demonstrate filename rules. The [descriptor generator format](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/tools/dtdesc/FORMAT) and [build integration](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/workbench/devs/datatypes/mmakefile.src) establish the source .dtd -> installed descriptor path.

Important: the current [ExamineData](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/workbench/libs/datatypes/helpfuncs.c#L481-L575) uses byte classification tables and a strict greater-than-75% ASCII threshold; certain byte values can terminate the ASCII scan. It searches the binary descriptor list for binary-classified input and also for generic/unmatched ASCII input. Therefore a simple DTF_ASCII descriptor cannot reliably recognize all valid UTF-8 Markdown, particularly BOM, CJK and non-Latin-heavy files. An empty file also needs explicit coverage.

Evaluate a narrowly patterned DTF_BINARY descriptor in GID_TEXT (text.datatype accepts DTF_BINARY file input as raw source; see [LoadText dispatch](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/workbench/classes/datatypes/text/textclass.c#L2306-L2350)) with validation of textual UTF-8 on opening. Compare a verified checker hook if necessary: the matcher calls a no-mask custom function separately from ordinary pattern checking, so a hook must enforce its own extension and bounded validation. Existing specific binary formats must still take precedence. Alternatively propose a narrowly scoped upstream UTF-8 detector improvement only if the descriptor path cannot meet the acceptance tests. Do not claim the descriptor choice is qualified until native tests. GroupID=text keeps current MultiView word-wrap behavior; document group (GID_DOCUMENT) may be more semantically appropriate for true mixed graphics; settle the public group/ID before release, with consumer compatibility tests.

### 3.2 Rendering after opening the class

The [graphics.library Text implementation](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/rom/graphics/text.c) indexes glyphs using individual UBYTE values within the TextFont character range. It is not a UTF-8 drawing API. Passing raw UTF-8 text to it will not render multilingual text correctly.

Keep the original UTF-8 bytes unchanged. Define precise display-text/source mapping; validate UTF-8, strip an optional initial BOM for parsing only, handle invalid input explicitly. For the first native proof use the system codepage where a correct conversion is possible, with explicitly marked fallback for unsupported glyphs; verify Portuguese accents. Do not silently corrupt copied text or overwrite the source.

AROS already has [utf8proc.library](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/workbench/libs/utf8proc/utf8proc.conf) for Unicode decoding/properties/grapheme boundaries and [FreeType2 infrastructure](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/workbench/libs/freetype2/ftglyphengine.c) for font handling. The latter also has a 256-entry codepage path. These are candidates, not proof of a fully Unicode-aware native text drawing/shaping pipeline. Investigate rendering of individual Unicode glyphs, measuring, fallback fonts, combining sequences, clipping and bidirectional shaping as separate stages; do not claim full Unicode until tested.

## 4. Parser selection

| Candidate | Strength | Trade-off |
|---|---|---|
| MD4C | Portable C, direct block/span/text callbacks, MIT, no required UI or browser | The consumer builds its own document model and decodes entities; parser supports extensions beyond formal GFM. |
| cmark | Reference-oriented CommonMark implementation and explicit syntax tree | Larger set of components; GFM extensions require additional work. |
| cmark-gfm | Strong GFM-oriented tree representation and extensions | More substantial build/configuration and extension registration; evaluate if MD4C does not meet the syntax gate. |

Provisional preference: MD4C **v0.6.0**, pinned [7fc1815a5eeba2af7d6120a76202bf59f3b6e6e4](https://github.com/mity/md4c/commit/7fc1815a5eeba2af7d6120a76202bf59f3b6e6e4). Check for newer fixes before vendoring. [Parser API](https://github.com/mity/md4c/blob/7fc1815a5eeba2af7d6120a76202bf59f3b6e6e4/src/md4c.h) uses explicit-length input and callbacks, including cancellation/error propagation. [Entity mapping](https://github.com/mity/md4c/blob/7fc1815a5eeba2af7d6120a76202bf59f3b6e6e4/src/entity.h) is separate; the callbacks pass entity tokens, not decoded glyphs. Reuse compatible licensed entity code or implement a tested decoder for named and numeric references, including two-codepoint entities. Copy callback payloads whose lifetime does not extend beyond parsing; never assume null termination.

Use [CommonMark 0.31.2](https://spec.commonmark.org/0.31.2/) as baseline; distinguish this from [formal GFM 0.29](https://github.github.com/gfm/). Test selected extensions separately: tables, strikethrough, task lists, autolinks. MD4C 0.6.0's GitHub convenience dialect also activates footnotes and admonitions, so set extension flags explicitly. No raw HTML execution; treat it as inert text or omit under a documented display policy. Test differences from the specification and report the restricted profile, not blanket CommonMark/GFM compliance. Project license is not yet selected; preserve the [MD4C MIT notices](https://github.com/mity/md4c/blob/7fc1815a5eeba2af7d6120a76202bf59f3b6e6e4/LICENSE.md) and verify AROS upstream acceptance before importing code (AROS source has its own licensing terms).

### Reproducible host probe

The exact v0.6.0 parser source was fetched from GitHub and compiled on x86-64 Linux, GCC 14.2.0, using the [probe](../../research/probes/md4c_callbacks.c). This is not an AROS build or an exhaustive conformance test.

Download md4c.c and md4c.h from the pinned source directory into a temporary folder alongside the probe; run:

```sh
cc -std=c11 -Wall -Wextra -O1 -g -fsanitize=address,undefined \
  -fno-omit-frame-pointer md4c.c md4c_callbacks.c -o probe
ASAN_OPTIONS=detect_leaks=0 ./probe
cc -std=c11 -Os -c md4c.c -o md4c.o
size md4c.o
nm -u md4c.o
```

Observed result:

- Callback smoke checks passed: heading, quote, table, task, strong, emphasis, inline code, link, image, strikethrough, entity token; no HTML callback with NOHTML set.
- Empty input returned success; callbacks remained balanced.
- Deliberate callback return 77 reliably aborted parsing and propagated the return.
- Raw BOM-prefixed input parsed successfully but yielded zero heading callbacks; the wrapper must strip the BOM before parsing.
- Host ASan/UBSan run exited zero. LeakSanitizer could not operate in the execution environment and was disabled for this run; leak freedom is not established.
- Host parser-only object from -Os: text 45,942 B, data 1,864 B, BSS 0 (47,806 B total per size). This is not installed AROS library size. Undefined symbols were bsearch, free, malloc, memcmp, memmove, qsort, realloc, strchr, strlen. No external graphical or OS-specific runtime dependency appeared in this host object. Verify AROS CRT availability, allocator ownership and resident library lifetime on actual targets.
- No m68k toolchain or AROS runtime was available here. Big-endian behavior remains untested.

## 5. Architectural direction and alternatives

```text
NewDTObject / MultiView / other DataTypes clients
                      |
              BOOPSI DataType adapter
                      |
          source bytes -> MD4C callbacks
                      |
             immutable document model
                      |
         width-aware layout + hit-test map
                      |
             native drawing backend
```

One semantic model should retain paragraphs, heading levels, nested ordered/unordered lists, quote blocks, literal code, thematic breaks, inline runs, links, image alternatives, table cells, and source/display offsets. Document lifetime is independent of the layout cache. Width and font changes trigger layout, not reparsing; a new document invalidates both. Keep geometry in checked wide coordinates; narrow only at the graphics call boundary. The initial format may omit full rendering features but should represent them explicitly rather than erase their semantics.

Two prototypes should use the same small model/fixtures:

- A: subclass text.datatype and emit styled Line segments. Fastest route to MultiView, uses inherited interaction and fixed-height scrolling; qualify the core before deciding it is sufficient. Headings may be bold, indentation/some spacing possible, but not genuine mixed sizes and inline images.
- B: independent DataTypes class (or text subclass overriding all incompatible behaviors) with native layout and renderer, using the AmigaGuide container as a reference. More work, but owns variable-height blocks, font runs, table layout, inline pictures, link hit-test, scrolling, selection/copy. Reuse datatypes superclass standard facilities; do not fork MultiView.

Recommendation: prove A early, but keep the portable model and layout interface independent so a complete version has a clear migration to B if requirements cannot be met. Do not extend system-wide text.datatype ABI or introduce a generic rich-text superclass until the proof establishes a real need and upstream agrees. No browser/HTML/Cairo dependency for the first pass.

## 6. Initial qualification roadmap (proposed)

| Gate | Deliverable | Exit evidence |
|---|---|---|
| R0 | Research baseline; decide initial API and license; exact parser version | Source references and reproducible host probe (partial, native work pending). |
| R1 | AROS build/package skeleton, descriptor & BOOPSI class, parser compiled into test harness; explicit error handling | Native x86-64: `NewDTObject` selects Markdown on ASCII, accented Portuguese, BOM, CJK, empty and uppercase-extension files; unrelated .txt, renamed binary and known file formats tested; clean absent library / allocation-error behavior. Verify m68k build. |
| R2 | CommonMark semantic model and line-list proof | Host conformance examples, separate security-profile divergences; native MultiView renders headings, paragraphs, emphasis, lists, quotes, code, rules; repeat resize, both scroll axes, save/copy contracts, cancellation, disposal. Parser runs once per document. |
| R3 | Renderer decision: native mixed fonts, variable-height layout and geometry | Native proof comparing A and B, with selection/hit-test, pixel/scroll limits, draw/clipping invariants. Explicitly choose the production class/superclass and GroupID before release. |
| R4 | GFM and local navigation | Tables (alignment/overflow), tasks (read-only), strike, links, anchors, bounded local picture loading using picture DataTypes; user-triggered external links only. No remote lookups or command execution on open. |
| R5 | Encoding and robustness | UTF-8 validation, tested Unicode display/fallback and clipboard policy; malformed input, deep nesting, long lines, large documents, empty and tiny windows, OOM, cancel on relayout/close, multiple instances, deterministic endian tests. |
| R6 | Release and upstream integration | Native hosted x86-64 and big-endian m68k qualification with evidence; packaging descriptor/class, build integration and docs; regressions for ascii, html, AmigaGuide and MultiView; proposed upstream PR after review. |

R0 is not fully accepted (no native test yet and original-code license selection provisional). The [portable core checkpoint](../portable-core.md) implements the host semantic-model portion of R2, selected GFM semantics of R4, and UTF-8/limits/ownership/failure-path portions of R5. MD4C v0.6.0 is pinned for this implementation; later portable checkpoints extend coverage, while native acceptance remains open. The [portable layout checkpoint](../portable-layout.md) adds the measured-unit reflow and logical hit-test portions of R2/R3/R5, initially with linear fallback for table cells. The [optional HarfBuzz checkpoint](../portable-shaping.md) proves real OpenType font metrics and single-script run shaping, with conservative LTR reflow. The [first Cairo rendering checkpoint](../portable-rendering.md) adds actual host glyph drawing, deterministic viewport clipping/scroll, font-pair lifecycle and ARGB32 image output for this serialized profile. The [GFM table checkpoint](../portable-tables.md) supersedes that fallback with bounded two-pass column layout, alignment, wrapped cells and horizontal overflow, rendered grid and hit testing (R4/R5 portable portions). The [code checkpoint](../portable-code.md) verifies both fence forms in CommonMark/GFM, measured tab stops and horizontal overflow for literal code lines (R2/R5 portable portions). The [interaction checkpoint](../portable-interaction.md) advances R2/R3/R5 with semantic UTF-8 ranges, plain selection and whole-code-block extraction, cluster-based LTR visual selection and optional lexical coloring. The [conformance checkpoint](../portable-conformance.md) adds the R2/R4/R5 portable corpus gate: all 652 CommonMark 0.31.2 semantic projections match, plus 51 selected GFM extension examples with nine verified upstream gaps, two output/profile differences and one crash-only pass. Fix the three upstream GFM work areas (table grammar/content loss, permissive autolinks, single-tilde precedence), and retain the inert HTML profile. The [navigation checkpoint](../portable-navigation.md) adds R2/R3/R5 portable code buttons, exact link activation intents, internal anchor geometry, click-versus-drag cancellation and conservative external/relative target classification. The [portable viewer checkpoint](../portable-viewer.md) adds a per-instance viewport controller, gestures, clamped scroll, resize-safe selection and bounded same-document anchor history (R2/R3/R4/R5). The [viewport and Unicode checkpoint](../portable-viewport-unicode.md) adds R2/R3/R5 portable page-local conservative ink indexing with a full reference fallback, measured scrolling work reductions and actual explicit fallback-face rendering for Han and Devanagari. Full script itemization/line-breaking/bidi and native Cairo/RastPort pixel/memory qualification remain open. The [Unicode segmentation checkpoint](../portable-unicode-segmentation.md) advances R2/R3/R5 with optional pinned Unicode boundary analysis (1,187/1,187 Unicode 15.1 grapheme cases) and conservative single-script CJK wrapping checked against whole-span shaping. Full paragraph line-break conformance, cross-style boundaries and bidi remain open. The [mixed-script LTR checkpoint](../portable-mixed-script.md) advances R2/R3/R5 with restricted grapheme-safe script items inside a semantic span, exact per-glyph font identity and composite shaping/selection, plus guarded mixed Han/kana/Latin wrapping. Full paragraph display mapping, contextual neutral resolution and bidirectional layout are still open. The [logical paragraph display checkpoint](../portable-display-paragraph.md) advances R2/R3/R5 with bounded, width-independent styled semantic/display maps, explicit tight-list inline group scopes, optional cross-style grapheme/line opportunity analysis and the 703-input/968-scope layout differential. The [portable bidi checkpoint](../portable-bidi.md) qualifies optional SheenBidi 2.7 (Unicode 15.1) with logical-byte mapping and 91,707/91,707 character cases through L2. The [directed line shaping checkpoint](../portable-bidi-shape.md) then adds grapheme-safe visual items, contextual HarfBuzz shaping and a separate Cairo line raster proof (7 focused groups). The [bounded Unicode line fitting checkpoint](../portable-bidi-wrap.md) adds automatic fit/reshape within one display scope, preserving logical gaps/separators, bounded overflow/cancellation and actual wrapped-scope raster (7 further groups). The [bidirectional interaction geometry checkpoint](../portable-bidi-geometry.md) adds visual cluster and dual-affinity caret geometry, disjoint selection rectangles, logical copy and exact link hits with retained mixed-direction scope raster (6 further groups). The [bidirectional document composition checkpoint](../portable-bidi-page.md) adds an experimental retained prose/heading/list/quote/table/rule page, aligned cells with horizontal overflow, cross-scope logical copy/selection, scrolled link hits and reflow-safe anchor geometry (5 further groups). The [literal-block integration checkpoint](../portable-bidi-literal.md) reuses the original code/HTML subtree layout and raster, syntax, copy buttons and semantic caret/selection inside the composed page (5 further groups), retaining the restricted LTR literal policy. The [bidirectional portable viewer checkpoint](../portable-bidi-viewer.md) connects that retained document to the shared controller, with gesture arbitration, affinity-aware reflow, local history, visual horizontal traversal and logical Select All (5 further groups). The [vertical navigation and drag-scroll checkpoint](../portable-bidi-vertical-drag.md) adds preferred-X vertical line traversal and bounded explicit drag-scroll ticks to the shared portable controller, fixing scope snapping under horizontal overflow (3 further groups). The [Unicode literal source-inspection checkpoint](../portable-unicode-literal.md) adds locally shaped RTL letters, explicit fallback and visible control/missing-grapheme labels without changing copied semantic UTF-8 bytes (4 further literal groups, 1 viewer group). Full language-aware and effect-preserving UTS #55 source display, inline-code policy, native focus/key/timer binding, complementary class/line-break corpora and native UAX #9 provider qualification remain open. The [remaining implementation and native acceptance checklist](../native-next.md) sequences all outstanding work against these gates. Native input/clipboard binding, optional OpenURL qualification, relative document resolution and cross-document history, full Unicode literal policy and native viewer binding, native RastPort conversion and native acceptance remain open. No native implementation gate is marked done.

### Graphics-port hardening workstream (accepted 2026-12-18)

The roadmap includes enabling actual synchronization in Cairo and actual task-local storage in Pixman on AROS, not merely documenting the legacy limitations. The detailed implementation and qualification gates are [C1a (Cairo mutexes), C1b (Pixman TLS), and C1c (integration)](0002-cairo-charset-unicode.md#8-graphics-port-hardening-roadmap). These are independent upstream-quality port changes, with separate candidate patches and native evidence. They feed R3 (rich renderer selection) and R5 (concurrency/robustness), and R6 must explicitly report their outcome.

The initial descriptor, parser and serialized renderer proofs are not blocked on these changes. A concurrent rich-renderer release must pass both port gates and the integration gate; if a gate proves infeasible on a target, keep the documented serialized/restricted profile and record a scope decision instead of declaring concurrency support. These tasks remain open; no AROS port change or native qualification has yet been performed.

## 7. Nonfunctional and safety requirements

- Read-only presentation; Save As/raw export must preserve original bytes if advertised; formatted plain-text clipboard copies must be based on logical document order, not wrapped line artifacts. Confirm clipboard encoding and distinguish raw export from displayed text. Advertise only supported methods, including DTM_WRITE, DTM_COPY, DTM_SELECT, printing as applicable.
- Never fetch remote resources or follow links automatically. Restrict image resolution to a documented local policy; normalize paths without escaping allowed root, limit image sizes and prevent recursive DataType instantiation. Show alt text for unavailable or rejected images. Confirm explicit safe opening of external URLs; reject shell/command/protocol abuse and dangerous navigation targets.
- Cap document size, nesting depth, node counts, rows/cells, resource allocations and geometry; check overflow before conversion to UWORD/WORD or MD_SIZE. On failure preserve previous committed layout or fail cleanly; no partial mutation of an active line list. Do not block GUI during parsing/layout; ensure object disposal waits or safely cancels workers, busy/sync attributes are balanced, and all allocations have deterministic ownership. Never depend on host byte order, unaligned memory accesses, compiler bitfield packing or pointer truncation.
- Test actual AROS hosted x86-64 and m68k environments rather than assuming host Linux success implies AROS success. Preserve licenses and avoid unnecessary dependencies or a new shared library unless justified.

## 8. Open decisions

1. Descriptor recognition strategy (DTF_BINARY, checker or targeted UTF-8 detector fix) and public group/ID.
2. Final rich rendering backend, fonts/shaping and UTF-8 clipboard policy. Backend settled 2026-12-19: [one rich renderer](../architecture.md).
3. Which GFM features are mandatory for initial release; raw HTML inert-text vs omission; optional footnotes/admonitions later.
4. Exact external-link and local-image policy; picture DataType failure/fallback.
5. Licensing for original code and third-party imports, AROS-compatible build/packaging, resource limits based on measured m68k footprint.
6. AROS-native test budget and availability of toolchains. The host probe and portable-core tests are evidence of parser/model behavior, not native qualification.
