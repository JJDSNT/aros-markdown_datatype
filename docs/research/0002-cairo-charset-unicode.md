# Research 0002 — Cairo, charset.library and Unicode text rendering

Date: 2026-12-18  
Status: source audit plus reproducible host-only rendering probe; **no AROS runtime qualification yet**.

This extends [Research 0001](0001-native-markdown-datatype.md), particularly R2 (line-list proof), R3 (renderer decision), and R5 (Unicode). The Markdown DataType remains an independent native DataTypes component, not an HTML viewer.

Baselines: [AROS 61f992d](https://github.com/aros-development-team/AROS/commit/61f992d572edb158001a1d665872ce19d2a39ea8), [contrib 918b13c](https://github.com/aros-development-team/contrib/commit/918b13c7488849e71a8d9a8abd5e0e46bb9d521d).

## 1. Actual availability in AROS

| Component | Source evidence | Role |
|---|---|---|
| Cairo 1.18.4 | [contrib build](https://github.com/aros-development-team/contrib/blob/918b13c7488849e71a8d9a8abd5e0e46bb9d521d/development/libs/cairo/mmakefile.src), [port patch](https://github.com/aros-development-team/contrib/blob/918b13c7488849e71a8d9a8abd5e0e46bb9d521d/development/libs/cairo/cairo-1.18.4-aros.diff) | Native C static link library; FreeType/fontconfig, image, PNG, PDF/PS/SVG backends; no X11. Not an Exec cairo.library in this port. |
| Fontconfig 2.16.0 | [contrib build](https://github.com/aros-development-team/contrib/blob/918b13c7488849e71a8d9a8abd5e0e46bb9d521d/development/libs/fontconfig/mmakefile.src) | Font matching; default Fonts:TrueType, configuration/cache under Fonts:fontconfig. Static library; depends on FreeType and libxml2. |
| FreeType2 | [AROS library](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/workbench/libs/freetype2/ftglyphengine.c) | Font/glyph engine; the AROS diskfont engine also has a 256-entry codepage path, which is not the same as accessing FT Unicode glyphs directly. |
| HarfBuzz 14.5.0 | [contrib build](https://github.com/aros-development-team/contrib/blob/918b13c7488849e71a8d9a8abd5e0e46bb9d521d/development/libs/harfbuzz/mmakefile.src) | Static libharfbuzz and libharfbuzz-icu. Shaping with FreeType. The port is configured with ICU support. |
| ICU | [contrib build](https://github.com/aros-development-team/contrib/blob/918b13c7488849e71a8d9a8abd5e0e46bb9d521d/development/libs/icu/mmakefile.src) | 78.3 for modern toolchains or 61.1 for older GCC. ICU can furnish bidi and boundary algorithms, but static code/data footprint and C++ cost need target measurement. |
| charset.library 45.0 | [AROS config](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/workbench/libs/charset/charset.conf), [public header](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/workbench/libs/charset/include/charset.h) | Shared native character-code and Unicode property/case tables. |
| utf8proc.library | [AROS API](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/workbench/libs/utf8proc/utf8proc.conf) | Explicit UTF-8 decode/encode/validation, Unicode properties and grapheme boundaries, normalization. |

These are source/build declarations, not proof the dependencies are installed in every AROS distribution or functional on every architecture. Pango is not present in the audited contrib development/libs directory; no Pango dependency is proposed. No new cairo.library is required to prove the approach.

Cairo upstream has later released 1.18.6; use the existing AROS-patched 1.18.4 as baseline for the first build and assess updates separately. Cairo's [license choices](https://www.cairographics.org/) are LGPL 2.1 or MPL 1.1. Static linking and transitive dependencies require review of distribution obligations / upstream acceptability; do not assume the choice of MD4C's MIT license covers the full executable.

## 2. Unicode library: what charset.library actually does

The upstream library is named **charset.library**, not unicode.library. [Commit 46b7022](https://github.com/aros-development-team/AROS/commit/46b7022a6eadcf116a8acab99535d166824a0b06), dated 2026-12-01, introduced the shared charset tables together with CRT locale work.

API from the public header/config:

- ObtainCharset(name), ObtainCharsetMIB(mibenum), ReleaseCharset(): acquire/release an immutable shared CharsetInfo. The currently defined ci_Kind is CHK_8BIT. Values map bytes 0x80..0xFF to Unicode, plus inverse mappings, classification and case tables. ASCII is implicit. Useful for explicit legacy import and optional system-codepage display/clipboard fallback.
- ObtainUnicodeData() / ReleaseUnicodeData(): acquire/release shared character-class ranges and simple uppercase/lowercase runs covering Unicode. This is data, not a complete text processing API.
- LanguageCharset(): locale-associated codepage selection. Locale should guide presentation/legacy policy, not override explicitly UTF-8 Markdown.

[Loader](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/workbench/libs/charset/charset_loader.c) loads LOCALE:Charsets/Unicode.uctbl, validates counts and ranges, decodes big-endian fields explicitly, exposes host-order immutable tables. [ObtainUnicodeData](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/workbench/libs/charset/obtainunicodedata.c) shares loaded data through reference counting and the loader request path. Check NULL on failure, release before closing library and never mutate/free these tables directly. Existing [CUnit tests](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/developer/debug/test/charset/cunit-charset.c) cover lookup, aliases, inverse mapping, Unicode, multiple tasks and low-memory paths; not run in this research session.

**Important distinction:** the CRT's [encoding implementation](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/compiler/crt/stdc/__encoding.c) has built-in algorithmic UTF-8 support and obtains only other encoding tables and Unicode data from charset.library. The public charset API is not a UTF-8 decoder service. It also does not expose full Unicode case folding, normalization, grapheme segmentation, bidi classes/algorithm or line-break tables, nor font lookup/glyph drawing. Do not infer these from the library name.

For Markdown, preserve UTF-8 bytes; use an explicit-length UTF-8 validator/iterator (utf8proc is already a native library, or a small checked decoder for minimal profile). For grapheme-safe selection, use utf8proc; avoid normalizing the original source; a separate normalized search index is permissible with mapping. Use charset.library deliberately where its table/codepage services add value, especially legacy encodings and compatibility fallback, and native locale-aware CRT facilities where appropriate. It is neither necessary to convert UTF-8 to eight-bit before Cairo, nor desirable: that would lose Unicode information.

This does not fix the pre-instantiation UTF-8 recognition issue in research 0001: datatypes.library descriptor matching must still be qualified (BOM, Unicode-heavy inputs, etc.).

## 3. Cairo is a renderer, not a text layout engine

Cairo accepts UTF-8 in its simple text API (cairo_show_text, cairo_text_extents, etc.). [Cairo documentation](https://www.cairographics.org/manual/cairo-text.html) explicitly limits this API to simple text uses; it must not be considered a full shaping engine. The advanced interface cairo_show_glyphs accepts explicit glyph IDs/positions. cairo_show_text_glyphs can preserve text/glyph clusters on supported output surfaces, but does not implement editing or selection inside a DataType.

Recommended production model for rich rendering:

```text
file descriptor -> source bytes (UTF-8, BOM handled)
      MD4C parser -> semantic blocks / inline runs
      font fallback + text analysis / bidi / segmentation
      HarfBuzz -> glyph IDs, advances, positions, byte clusters
      document layout -> wrapped lines, block geometry, hit tests
      Cairo -> viewport / bounded tiles (glyphs, shapes, images)
      AROS graphics bridge -> clipped GadgetInfo RastPort
      BOOPSI DataType public methods/attributes -> MultiView
```

- Use a font resolver (Fontconfig/FreeType, controlled local paths, no I/O during draw). Select actual fonts containing needed glyphs, and pass the SAME face and compatible size/scale to the shaping/renderer; keep face lifetime valid, never mutate a shared FT_Face concurrently. Cairo can construct a font face directly from FreeType or a Fontconfig pattern. Convert HarfBuzz glyph metrics to Cairo user-space coordinates with correct baseline and y-axis conventions; do not shape once and then draw the original string with cairo_show_text.
- HarfBuzz deals with shaping of runs, not paragraph bidi, font fallback, wrapping or justification. See [HarfBuzz scope](https://harfbuzz.github.io/what-harfbuzz-doesnt-do.html) and [cluster model](https://harfbuzz.github.io/clusters.html). Evaluate ICU (bidi, break iterator) in full profile after measuring dependency size. UAX #9 (bidi), #14 (line breaks), #29 (graphemes/word boundaries) are distinct policies. A restricted first profile can support LTR with documented limitations, never claim complete Unicode merely because UTF-8 strings render. Test Portuguese accents in NFC and NFD, CJK with fallback, Greek/Cyrillic, Hebrew/Arabic mixed with Latin, combining marks, emoji/ZWJ without presuming color font support.
- Keep logical text/source byte ranges associated with shaped glyph clusters and visual geometry; selection/copy must track graphemes and logical order, not underlying raster pixels or byte count. Link hit testing, search highlighting and line wrapping belong to the document engine; Cairo only draws the final geometry.

## 4. Bridging Cairo to native DataTypes / RastPort

There is a highly relevant in-tree example: the alternative Cairo renderer of [VPDF Poppler](https://github.com/aros-development-team/contrib/blob/918b13c7488849e71a8d9a8abd5e0e46bb9d521d/vpdf/poppler.cpp#L455-L566) uses an ARGB32 image surface with an opaque background; its [page view](https://github.com/aros-development-team/contrib/blob/918b13c7488849e71a8d9a8abd5e0e46bb9d521d/vpdf/mcc/pageview_class.c#L370-L390) transfers pixel data using WritePixelArray, choosing ARGB32/BGRA32 by endianness. VPDF is a program, not a DataType, and contains separate Splash/Cairo code paths; do not claim Cairo is necessarily the active VPDF backend in every build. It confirms a source-level bridge pattern.

For a DataType use the RastPort provided through GM_RENDER (not a private MUI window or external viewer), obey the domain/clip and existing DataTypes lock/layout contracts. Use image surface API and cairo_surface_flush before reading data; use actual stride (not width*4 assumptions), validate geometry and narrow the graphics API's arguments only after bounds checks. Restore RP state and honor screen pens/preferences.

[Cairo pixel contract](https://www.cairographics.org/manual/cairo-Image-Surfaces.html): ARGB32 pixels are native-endian words with premultiplied channels. For an opaque viewport painted against the chosen screen background, alpha is 255, so use:

- big-endian: RECTFMT_ARGB32 (bytes A,R,G,B);
- little-endian: RECTFMT_BGRA32 (bytes B,G,R,A).

The [AROS WritePixelArray docs](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/workbench/libs/cgfx/writepixelarray.c#L63-L117) specify byte order and AROS extensions. RGB24 also uses 32-bit words in Cairo; if choosing that format use appropriate unused-channel formats, not packed three-byte RGB. Non-opaque surfaces cannot be fed directly to WritePixelArrayAlpha: [WritePixelArrayAlpha](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/workbench/libs/cgfx/writepixelarrayalpha.c#L52-L69) expects bytes ARGB, and the [HIDD source-over helper](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/rom/hidds/gfx/gfx_bitmapclass.c#L3080-L3116) is non-premultiplied. Either precompose against the correct background (preferred initial path) or explicitly unpremultiply, reorder, handle zero alpha, and test against real target compositing. No in-place modification of a Cairo buffer without the correct dirty/flush contract.

Cairo is not tied to RTG, but the chosen AROS blit path is: WritePixelArray's source checks for HIDD bitmaps ([implementation](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/workbench/libs/cgfx/writepixelarray.c#L137-L188)); no guarantee for classic planar/low-color screens. Qualify RTG/HIDD first, then define palette conversion/quantization or a graphics.library native fallback. Study [picture.datatype's remapping/layout](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/workbench/classes/datatypes/picture/pictureclass.c#L893-L1060). An A8 glyph-mask path using [BltTemplateAlpha](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/workbench/libs/cgfx/blttemplatealpha.c) may reduce memory for text, but it too needs compatible destinations and native tests. Do not make supported screen depth assumptions without evidence.

For performance and m68k resource constraints, rasterize only a visible viewport or dirty tiles rather than the whole document. Example nominal ARGB32 allocations (without overhead): 640x480 ~1.17 MiB, 800x600 ~1.83 MiB, 512x128 tile 256 KiB. Real allocations use Cairo stride and checked multiplications; limit dimensions, cache, glyph/font state and source images, recycle on resize/dispose. Keep semantic layout immutable for a completed generation; use scroll offsets to determine visible blocks. Relative draw coordinates must remain in the destination's supported range.

## 5. Critical port caveat: concurrency and resident library lifecycle

The [AROS-specific Cairo patch](https://github.com/aros-development-team/contrib/blob/918b13c7488849e71a8d9a8abd5e0e46bb9d521d/development/libs/cairo/cairo-1.18.4-aros.diff) defines CAIRO_NO_MUTEX and removes pthread link requirements. This is significant for a DataType, where independent clients may concurrently instantiate, relayout, render or dispose objects. Merely giving each object its own cairo_t is not proof of safety.

Before adopting Cairo inside a resident class:

- Serialize **all** calls into the shared Cairo module instance (including font/face/cache and surface creation/destruction) with a library-wide Exec semaphore or one renderer worker. Avoid holding Layer/Gadget locks across expensive font discovery/layout or waiting for renderer completion; keep published buffers stable; GM_RENDER can blit completed output without calling Cairo. Inspect transitive Fontconfig/FreeType/Pixman/CRT thread-safety and shared-library ownership; an object lock alone is insufficient.
- Explicitly manage library bases and allocator ownership across GUI/layout worker tasks and clients. Audit static-link initialization/finalization, expunge/reopen, concurrent instances and error paths. Never call global Cairo/fontconfig cleanup while another object uses it. [FreeType face ownership notes](https://www.cairographics.org/manual/cairo-FreeType-Fonts.html) are relevant.
- Test reentrant behavior, resize/cancel/close during rendering, and repeated load/unload. Do not patch global AROS Cairo or create a cairo.library merely to get the first proof working.

Static link-in of Cairo and dependencies is feasible in principle but has not been built as an AROS DataType here. Measure installed stripped size, binary relocations, dependencies, peak resident memory, per-tile latency and CPU under both x86-64 and m68k. Fontconfig (libxml2), Pixman (plus FreeType, PNG/zlib) and HarfBuzz/ICU may dominate the MD4C parser's footprint; no native sizes measured. A contrib-first DataType is a natural location if the advanced backend requires contrib; a direct dependency from AROS core to contrib should not be introduced without upstream agreement.

## 6. Host probe

[Reproducible script](../../research/probes/cairo_unicode.py) uses Linux shared libraries via ctypes, not AROS ABI; run `python3 research/probes/cairo_unicode.py` on a host with Cairo, HarfBuzz, Fontconfig CLI and DejaVu Sans. This environment used Cairo 1.18.4, HarfBuzz 10.2.0 (not the AROS port version), x86-64 little-endian.

Results:
- A half-transparent red pixel and opaque blue pixel rendered into ARGB32: raw bytes `00008080ff0000ff`, stride 8. Converting the first pixel to straight ARGB yields `80ff0000`. Simulated LE/BE decoding passed; actual BE execution remains pending.
- With DejaVu Sans, simple Portuguese "ação" produced matching glyph indices through Cairo simple conversion and HarfBuzz.
- The decomposed "a" + combining acute produced 2 glyphs in Cairo simple conversion and 1 in HarfBuzz.
- Arabic "سلام" produced 4 nominal glyphs in Cairo simple conversion and 3 shaped glyphs from HarfBuzz (including joining/ligature). HarfBuzz cluster positions were 6, 2, 0 (UTF-8 byte offsets in visual glyph order).

This is direct evidence that the advanced shaping path is relevant even for decomposed Latin text. It does not establish complete Unicode coverage, font fallback, bidi, native rendering or native byte-order behavior.

## 7. Recommendation and decision gates

Original text.datatype inheritance remains a useful baseline proof (cheap rendering and built-in selection) but its fixed-row/single-font rendering contract is not sufficient for richer documents. Cairo changes the preferred direction: investigate a native BOOPSI DataType with its own document geometry and **Cairo as primary rich renderer**, rather than extend the text renderer to do vector glyph layout. It may still use the text superclass for selected input/attributes only if all incompatible scroll/render/input/copy contracts are correctly overridden and tested. GID_TEXT vs GID_DOCUMENT remains a compatibility decision before release.

Do not introduce a shared generic richtext.datatype, Pango port or new cairo.library without concrete proof of need. Keep a narrow renderer interface so a simpler native backend can support low-memory/non-HIDD targets where appropriate. The goal is a single Markdown DataType with documented capability levels, not a browser-based split.

Add these qualification tasks to R3/R5 of research 0001:

| Gate | Proof required |
|---|---|
| C1: linkage/lifecycle | Build a test module against existing contrib Cairo pkg-config/link libraries, verify Open/Close/expunge/reopen and two instances. Audit mutex-free Cairo and dependent libraries; enforce serialization. x86-64 and m68k build results. |
| C1a–C1c: graphics-port concurrency | Enable Cairo mutexes and Pixman task-local storage and qualify the integrated stack as specified in section 8; required before concurrent rich rendering is advertised. |
| C2: native rendering | DataType GM_RENDER blits an opaque Cairo surface/tile to its clipped RastPort; correct RGB swatches, UTF-8 accented words, fonts of different sizes, line/ruler/box. No app-level MUI dependency. Validate endian/stride and HIDD vs low-depth failure/fallback. |
| C3: Unicode | Explicit UTF-8 validation; missing charset data fallback; charset legacy mapping (optional); utf8proc grapheme boundaries; same-font HarfBuzz/Cairo glyph positioning. Mixed scripts, NFC/NFD, clipping and selection/copy logical order. No incorrect claims of full bidi/fallback. |
| C4: scalability and interaction | Reflow without reparsing, font fallback, link hit-test, table width, local images via native DataTypes, dirty tile scrolling, memory cap, resize/cancel/close. Mixed-direction/break opportunities using measured ICU or equivalent if full profile demands it. |
| C5: architectural selection | Compare installed size, CPU, peak resident memory, quality and port compatibility across line-list/plain native backend and Cairo backend. Decide production class, release feature set, contribution repository and licenses. **Closed 2026-12-19** as a choice between architectures: see [the decision](../architecture.md). Licences and contribution repository stay open. |

All C gates are pending native qualification. No new dependencies have been imported or AROS core files changed in this research round.


## 8. Graphics-port hardening roadmap

2026-12-18 — accepted into the project roadmap: enable Cairo mutexes and Pixman task-local storage on AROS, subject to native feasibility and qualification. Separate upstream/contrib hardening tasks; no Cairo or AROS core changes made.

The port currently disables Cairo mutexes unconditionally for __AROS__ and deliberately skips pthread dependency probes in Meson ([patch](https://github.com/aros-development-team/contrib/blob/918b13c7488849e71a8d9a8abd5e0e46bb9d521d/development/libs/cairo/cairo-1.18.4-aros.diff)). That explains the situation but does not establish that AROS lacks synchronization primitives.

Cairo 1.18.4 provides a portability boundary in [cairo-mutex-impl-private.h](https://codegraph.jelmer.uk/cairo/1.18.4-3/src/cairo-mutex-impl-private.h) and [cairo-mutex.c](https://codegraph.jelmer.uk/cairo/1.18.4-3/src/cairo-mutex.c), including ordinary and recursive locks, try-lock, initialization, static mutex declarations and finalization.

### Historical baseline

Both constraints are inherited, not recent regressions:

- Cairo 1.10.2 was already built with `-DCAIRO_NO_MUTEX` in [Matthias Rustler's 2011-03-14 AROS makefile](https://github.com/aros-development-team/AROS/blob/6012e5d526cc6ad6a7ae777d5085313551c99982/workbench/libs/cairo/src/mmakefile.src). The same policy appears in the [1.12.0 patch (2012)](https://github.com/aros-development-team/contrib/blob/1d3008365ad2ca18726a19e55e8b00b6e7f688bd/development/libs/cairo/cairo-1.12.0-aros.diff), [1.12.14 patch (2014)](https://github.com/aros-development-team/contrib/blob/b1f179a5c05a0ba092aef4daf2de5259fe2525b7/development/libs/cairo/cairo-1.12.14-aros.diff), [1.16.0 patch (2026)](https://github.com/aros-development-team/contrib/blob/91eba800dd8e346a62bfe68b448dd130c08cf00f/development/libs/cairo/cairo-1.16.0-aros.diff) and [1.18.4 update by Bo Ståle Kopperud (bsek)](https://github.com/aros-development-team/contrib/commit/469dafffecad5c2fed93101dbe658586b79b53fb).
- Pixman's [2011-03-13 AROS makefile](https://github.com/aros-development-team/AROS/blob/a80cc05f6569aea82414b222d176bdae514d3d9c/workbench/libs/pixman/mmakefile.src) already passed `PIXMAN_NO_TLS`. Nick Andrews (Kalamatee) preserved it in the [0.46.4 update](https://github.com/aros-development-team/contrib/commit/f7b03f54380307c6f4417db1e0ed786b21a82a2a).

No earlier working support has been identified in the examined history. Treat both as enhancements, not regressions. Consult the recent port contributors before proposing upstream changes.

### C1a — Enable Cairo mutexes (open)

Two implementation candidates:

- POSIX backend: AROS already has a static [pthread link library](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/compiler/pthread/mmakefile.src). Its mutexes wrap Exec SignalSemaphore ([init](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/compiler/pthread/pthread_mutex_init.c), [lock](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/compiler/pthread/pthread_mutex_lock.c)). Re-enable the Meson link probe using target-compatible -lpthread and publish the dependency to static consumers, rather than presume -pthread is supported. The [header](https://github.com/aros-development-team/AROS/blob/61f992d572edb158001a1d665872ce19d2a39ea8/compiler/pthread/pthread.h) defines PTHREAD_RECURSIVE_MUTEX_INITIALIZER without the _NP suffix used by Cairo. Adapt it if needed. More importantly, the implementation's lazy initialization of static locks is not synchronized; explicitly initialize and publish all Cairo locks safely before concurrent use, or fix the pthread primitive separately. Do not simply undefine CAIRO_NO_MUTEX.
- Native Exec backend (provisional preference): select an AROS-specific implementation within Cairo's existing mutex abstraction, using struct SignalSemaphore, InitSemaphore(), ObtainSemaphore(), AttemptSemaphore(), and ReleaseSemaphore(). Exec semaphores allow owner recursion; verify ordinary vs recursive try-lock/ownership semantics against Cairo's contract. Use explicit initialization for global and dynamic mutexes; do not assume an all-zero SignalSemaphore is ready. Correct once-only publication / memory ordering and initialization on configurations without lock-free atomics are mandatory (Cairo's generic initializer has an atomic and a non-atomic branch). Keep initialization serialized before publication to tasks, and finalize only after quiescence; native semaphores have caller-owned storage. Check Exec base access from statically linked consumers, no waiting in forbidden/interrupt context, reentrancy, and repeated resident open/expunge.

**Dependency caveat discovered:** [Pixman 0.46.4 AROS build](https://github.com/aros-development-team/contrib/blob/918b13c7488849e71a8d9a8abd5e0e46bb9d521d/gfx/libs/pixman/mmakefile.src) passes PIXMAN_NO_TLS, and its [config](https://github.com/aros-development-team/contrib/blob/918b13c7488849e71a8d9a8abd5e0e46bb9d521d/gfx/libs/pixman/aros/pixman-config.h) does not select compiler TLS or pthread_setspecific. Pixman's upstream code uses per-thread fast-path cache state; the NO_TLS fallback is not a thread-safety guarantee. Audit the exact 0.46.4 fallback and restore genuinely task-local state or safely serialize the shared cache/library access; do not claim thread-safe rendering merely because Cairo's local mutex macros are enabled. FreeType, Fontconfig, HarfBuzz/ICU and the resident CRT lifecycle must also be checked. A lock in one statically linked Cairo copy cannot defend unrelated consumers of shared Pixman state.

### C1b — Enable Pixman task-local storage (open)

**Research 0003:** [Exact-release audit, AROS feasibility findings and P0–P5 qualification plan](0003-pixman-tls-concurrency.md). In addition to cache isolation, this gate now explicitly includes safe initialization/publication of Pixman's global dispatch chain (constructor disabled in the existing port), checked failure fallback that bypasses the cache, and residency/foreign-task lifecycle. Compiler emulated TLS is wired into the AROS collector but runtime suitability remains unproven; compare it with the native task-resource path before choosing.

Independently audit the upstream Pixman 0.46.4 TLS selection, storage lifetimes and fast-path cache. Compare compiler-provided TLS, AROS-compatible pthread key APIs (including first use and task-exit cleanup), and native per-task storage if available to the relevant static/resident consumers. Verify the chosen mechanism on each ABI rather than assuming that host TLS works in an AROS library; do not merely remove `PIXMAN_NO_TLS`. An alternative cache design with explicit synchronization may be evaluated if true task-local storage is not feasible, but is a separate documented scope decision, not acceptance of the TLS gate. Preserve existing pixel and endian behavior, avoid cross-task cache contamination and avoid leaks or stale task-identity reuse.

### Native acceptance gates

| Gate | Required implementation and exit evidence | Status |
|---|---|---|
| C1a — Cairo mutexes | Prove a working native Exec or qualified POSIX mutex backend; remove the unconditional no-mutex configuration on qualified targets. Test global/static and dynamic initialization, two tasks racing first use, recursion, try-lock, contention, balanced ownership, error recovery, and quiescent teardown/reopen. Verify ABI/dependencies, atomics and publication semantics. | Open |
| C1b — Pixman TLS | Qualify real task-local fast-path cache storage; remove the unconditional no-TLS flag on qualified targets. Stress concurrent first use, task isolation, reuse and termination, cleanup under allocation failure and repeated task/module lifetimes. Compare rendered results to serialized reference. | Open |
| C1c — Integrated concurrency | Build and exercise both candidate ports and transitive FreeType, Fontconfig, HarfBuzz/ICU/CRT paths with independent Cairo contexts/surfaces, competing DataType instances, font/cache pressure and resize/cancel/dispose; compare deterministic pixels, check deadlocks, leaks, use-after-free and resident open/expunge/reopen. Verify distinct mutable objects or explicit synchronization. | Open |

For C1a/C1b/C1c, qualify AROS hosted x86-64 and big-endian m68k separately; record build, runtime, relocation/dependency and test results, including a multicore execution where available. Keep changes focused on the pinned port versions initially. Submit separate upstream-quality patches (Cairo and Pixman in contrib; a native CRT/Exec prerequisite only if evidence warrants a separate core change). No Markdown DataType ABI change is implied.

C1 (baseline linkage/lifecycle) and the initial serialized-render proof may proceed in parallel with these port enhancements. R3/R5 use C1a/C1b/C1c for the concurrent rich-renderer qualification. Until all three gates pass, retain the serialized-renderer fallback and do not advertise thread-safe rendering; serialization inside a DataType copy alone cannot protect unrelated shared-library consumers. If native support is infeasible for a target, document the blocker, fallback boundaries and explicit release-scope decision. R6 must report the gate outcome rather than silently waive it.

Both enabling tasks are planned deliverables; **no native implementation or test has been completed**.
