# Remaining implementation and native acceptance checklist

Date: 2026-12-18. This is a work-order checklist for the existing
[R0–R6 roadmap](research/0001-native-markdown-datatype.md#6-initial-qualification-roadmap-proposed),
not a new independent roadmap. Keep R0–R6 as the authoritative acceptance
gates. Do not count host success as a native gate pass. The DataType
remains independent of Sapience, Bellatrix and other application projects.

The architecture, including which renderer ships, is settled in
[architecture.md](architecture.md); the rules for all further work are in
[engineering-guidelines.md](engineering-guidelines.md).

## Order of work (revised 2026-12-19)

This replaces the parts of the lists below that planned two renderers or a
cache per renderer. R0-R6 stay the acceptance criteria.

### Track A, the DataType

| Step | Contents | State |
|---|---|---|
| A1 | Optimization of the [bidi compositor](bidi-compositor.md): no fixed ceilings, substitutes, bounded memory, linear cost | done |
| A2 | [Native integration](native-class.md): shared fonts, own stack, serialized rendering, results made without memory refused, text as contingency | done on hosted x86-64 |
| A3 | [Comparison](renderer-comparison.md) under equal conditions (gate C5) and incorporation of the optimizations | done: text rows by block, left-to-right shortcut, guess of breaks, adding of words, rare cancellation questions |
| A4 | Internal convergence, [build profiles](build-profiles.md), comparative qualification | done, for Linux and hosted AROS x86-64: [criteria and evidence](build-profiles.md#qualified-scope). Nothing is claimed for other systems |
| A5 | Portability, robustness and final qualification for production | open: [what it needs](#what-a5-needs) |

### Track B, the libraries

Permanent, outside this repository, useful to every consumer, each item in a
branch of its own. The [inventory and its nine steps](upstream-contributions.md#roadmap)
are the only plan for it. It does not hold up track A, except that step 1
(FreeType) blocks production. A workaround of track A goes when its item in
track B is qualified: see
[the table](aros-bugs-and-limitations.md#workarounds-and-when-they-go).

### What A5 needs

"Compiled" is not "run". Nothing measured on x86-64 stands for another system.

| Requirement | State |
|---|---|
| m68k: build, run, time, memory and stack of the three profiles | not compiled: no toolchain of central quality here |
| Big-endian: pixels, clipboard, file sizes | not run; comes with m68k |
| i386: run | our code compiles for the three profiles; never run |
| Several processors | not run; blocked by the life cycle of the copy process |
| FreeType without memory (F1) | open; blocks production |
| Choice between the profiles for each system | after the figures of m68k |

### Known weak points, not planned yet

- A large code block is remade whole when it comes back into view: up to 21 ms
  on the host, 11 ms on average for far jumps in the class.
- Prose takes 1.6 to 2.6 times the time of the prototype of the original
  compositor. Where it goes, and what could still be taken over, is in
  [renderer-comparison.md](renderer-comparison.md#what-is-left). Best next
  step: a word table that grows with the text.
- One block is laid out without a question inside its longest steps, so the
  wait after a cancellation grows with the largest block: about 0.2 ms for each
  KB on this machine, 50 ms at worst of what was measured.
  Parsing a file cannot be cancelled: 0.04 ms for each KB.
- A single stretch of 524,289 to 1,048,575 characters without any break is
  shown as text rows: a limit of HarfBuzz 14.5.0
  ([C13](upstream-contributions.md#c-cairo-pixman-harfbuzz)).
- The user is not told how many characters were replaced by marks.

### Pending, as set by the owner on 2026-12-19

| Item | Consequence |
|---|---|
| FreeType when memory runs out | blocks production |
| Life cycle of the copy process with several processors | blocks SMP qualification |
| Opening external links | function |
| Run on native i386 | qualification |
| Run on m68k and big-endian | qualification |
| Minimal reproduction of the posixc defect | AROS infrastructure, outside the DataType |
| Smaller stack reserve, if shown to be safe | later optimization; 128 KB until then |

## What can be advanced before AROS access

- [x] Portable semantic parser/layout/shaping, host Cairo image rendering,
  code highlighting, selection and copy extraction, strict link/button
  hits, anchor classification and same-document anchor scrolling.
- [x] [Portable viewer controller](portable-viewer.md): per-document
  viewport, pointer gesture cancellation/selection, clamped scroll,
  reflow and bounded internal back/forward history.
- [x] [Viewport and Unicode checkpoint](portable-viewport-unicode.md):
  per-page vertical ink index (reference/fallback retained) and ordered
  explicit font fallback for whole single-script LTR spans; exact host
  pixel comparisons, byte selection and traversal evidence.
- [x] [Optional Unicode segmentation](portable-unicode-segmentation.md):
  pinned libunibreak boundary adapter, 1,187 Unicode 15.1 grapheme cases,
  validated single-script Han/Hiragana/Katakana prose wrapping with
  exact HarfBuzz shaping guard, no mandatory core dependency.
- [x] [Optional mixed-script LTR itemization](portable-mixed-script.md):
  grapheme-safe script ranges inside a semantic span, exact multi-face
  shaping/caret geometry and verified mixed Latin/Han/kana wrap;
  default core/profile unchanged.
- [x] [Logical paragraph display projection](portable-display-paragraph.md):
  bounded semantic/display byte mapping, paragraph/heading/cell/tight
  list groups, full-scope optional grapheme/line opportunities and
  cross-style grapheme selection API; 703/703 corpus input differentials
  (968 scopes). Existing visual layout stays unchanged.
- [x] [Portable bidi provider and byte mapping](portable-bidi.md):
  optional SheenBidi 2.7 (Unicode 15.1), 91,707/91,707 character corpus
  cases, independent paragraph/line results; native qualification open.
- [x] [Directed line shaping and Cairo raster proof](portable-bidi-shape.md):
  optional visual item ordering, contextual shaping across link/style
  boundaries, atomic cross-style graphemes, mirrored punctuation,
  fallback and actual line pixels, 7 focused host groups. Separate
  from existing page renderer; no visual selection/navigation accepted.
- [x] [Bounded Unicode line fitting and wrapped-scope raster](portable-bidi-wrap.md):
  exact candidate reshape/fit loop over whole-display opportunities,
  logical consumed vs visible ranges, mandatory separation, overlong
  unit overflow, cancellation and work budgets; 7 focused groups.
  One scope only; whole-document layout remains open.
- [x] [Bidirectional geometry and retained scope renderer](portable-bidi-geometry.md):
  visual cluster/caret geometry, dual affinity, visual traversal, disjoint
  logical selection rectangles, logical copy and exact link hits, optional
  selection/caret raster, 6 focused groups. Scope-only, not a viewer.
- [x] [Experimental bidi document composition](portable-bidi-page.md):
  retained prose/heading/list-group and table-cell layouts, quotes/rules,
  column expansion/alignment, scrolled viewport/link intents, anchor Y,
  cross-scope logical copy/selection and reflow restoration; 5 groups.
  Initial profile rejected code/HTML; extended by the next checkpoint.
- [x] [Literal-block integration](portable-bidi-literal.md): shared original
  code/HTML subtree layout and raster, fence/tab/overflow semantics,
  syntax switch, code copy button/action including empty blocks, exact
  semantic literal caret restoration and cross-entry copy; 5 groups.
  Initial restricted LTR shaping superseded by the source-inspection checkpoint.
- [x] [Bidirectional portable viewer](portable-bidi-viewer.md): shared
  controller, click/drag/cancel, copy and link intents, dual-affinity
  caret reflow, scroll/history, visual horizontal keyboard selection
  and logical Select All; 5 groups. Native event binding remains open.
- [x] [Vertical navigation and drag-scroll](portable-bidi-vertical-drag.md):
  preferred-X visual line traversal and logical selection, table-column
  policy, bounded host-driven drag scroll in both profiles, overflow hit
  correction; 3 further groups. Native timer/key/capture binding open.
- [x] [Unicode literal source-inspection profile](portable-unicode-literal.md):
  isolated same-script RTL letters, original semantic bytes, explicit
  fallback, atomic visible control/missing-grapheme labels, literal and
  keyboard tests; 5 further groups. Not full UTS #55 compliance.
- [x] [Complementary Unicode conformance audit](portable-unicode-conformance.md):
  770,241/770,241 expanded class-based BidiTest cases; LineBreakTest 15.1
  exact known-difference gate (771 raw differences, strict probe fixes 119)
  and grapheme-safe adapter invariants. No production behavior change.
- [x] [Independent libunibreak 8.0.1 candidate](portable-unibreak-candidate.md):
  155 vs 771 raw differences against the same historical line corpus;
  19,338/19,338 strict-CJ and 766/766 grapheme Unicode 17 cases,
  full optional renderer regression and eight identical fixture PNGs.
  Both pins remain independently selectable; see the default promotion below.
- [x] [Combined Unicode 17 bidi/segmentation candidate](portable-sheenbidi-candidate.md):
  SheenBidi 3.0.0 plus exact upstream #61 backport, no scratch/TLS pool;
  both bidi corpora, exhaustive 1,112,064 scalar property audit, nine
  recovered injected OOMs, combined host renderer and byte-identical fixtures.
  Native atomics and lifecycle remain open.
- [x] Promote the host-qualified Unicode 17 pins to the optional build
  default after successful normal/sanitized CI (50395043843). Historical
  pins remain explicit regression options with separate build directories;
  the core-only and original LTR Cairo profiles remain unchanged.
- [ ] Extend bidi allocation-failure coverage, memory/time and native
  compiler/provider qualification; qualify script/font property alignment with
  the default Unicode 17 providers and scope-level tailoring
  before accepting the native rich-renderer profile.
- [ ] Integrate the logical display stream into paragraph-level Unicode
  itemization/line-breaking (resolve audited line-break gaps, language/punctuation
  tailoring), font discovery/style matching and emoji/color fallback.
  The experimental bidi page composes prose/lists/tables and source-order
  Unicode code/HTML inspection with syntax and copy controls. Full UTS #55
  lexical atom ordering, effect-preserving invisible visualization,
  complete default-ignorable and inline-code policies remain open.
  Complete bidi page support remains open. Compare native charset.library and
  utf8proc.library before choosing production segmentation provider;
  qualify optional libunibreak on each native architecture if retained.
- [x] Interactive costs of the compositor: bounded glyph cache, skipping of
  what is outside the view, reuse of measures on resize, linear scaling
  ([figures](renderer-comparison.md#after-the-convergence-work)).
- [ ] Native timer-driven drag scrolling and vertical key binding, focus
  order, navigation and search. Distinguish raw Markdown export from plain
  displayed text and expose only methods supported by the native class.
- [ ] Address documented upstream GFM differences (tables, permissive
  autolinks, single-tilde precedence) against pinned oracle; keep raw HTML
  inert. No silent rebaseline. Qualify a newer parser or upstream changes
  separately before changing the pinned version.
- [ ] Retain the existing portable regression gate and prepare native
  positive/negative cases. Keep changes scoped; avoid implementing OS
  interfaces by guesswork. Use the AROS SDK artifacts if published,
  verifying architecture/build ID, provenance and hashes; local tooling
  does not require Bellatrix or Sapience.

## Native checkpoint: portable core and type detection (2026-12-19)

`tests/aros/run.sh` boots hosted x86-64 (aros-sdk pair `2026-12-12-37ec9a91d0-image`)
and checks, in the guest:

- the four portable core test programs, and that the semantic JSON of
  `tests/fixtures/render.md` is byte-identical to the Linux host output;
- `native/Markdown.dtd` against 28 files: 19 Markdown documents, 9 others
  that must keep their previous type.

Detection design: datatypes.library classifies the first 64 bytes, and any
UTF-8 continuation byte 0x80-0x9F (except 0x9B) makes a file binary. ASCII
files with no specific type are also looked up in the binary list, so one
`DTF_BINARY` descriptor with a name pattern covers both; no AROS change is
needed. `Priority=3` puts the name ahead of two- and three-letter signatures
(`P1`, `DOS`, `ID3`) that real documents can start with. Consequences: a
binary file named `.md` (for example a Mega Drive ROM) is also selected, so
the class must reject it cleanly; IFF files are still recognised as IFF.

Do not install the descriptor without the class (next section): opening a Markdown file then
fails with DTERROR_UNKNOWN_DATATYPE (2000), where plain ASCII ones used to
open as text. This is partial R0/R1 evidence, not an accepted gate: the class,
clipboard sources and big-endian m68k remain open.

## Native checkpoint: minimal class (2026-12-19)

`native/` builds `markdown.datatype`, a read-only subclass of `text.datatype`,
outside the AROS tree (`make -f native/Makefile`). It parses the source once
and lays it out for the object's width on the DataTypes layout process; the
superclass keeps the font, drawing, scrolling, selection, copy, raw save and
printing. AROS problems found on the way, and what we do about them, are in
[aros-bugs-and-limitations.md](aros-bugs-and-limitations.md). `src/amdt_textrows.c` turns a document into rows of text
runs and is portable, so the host tests it with sanitizers.

`tests/aros/run.sh` checks, on hosted x86-64, in a real window: the displayed
lines equal the host's at each width, for a short and a 9000-row document;
resize bursts, scrolling and its range after reflow; clipboard copy; raw save
equal to the source; binary data refused and ISO-8859-1 files accepted; no
memory lost over repeated opening and closing during layout; and MultiView
showing the document. It also covers:

- selection with real X pointer input: across runs and rows, upwards, double
  click, starting under the text, on a document without rows, and a layout
  while the button is held;
- `DTM_PRINT` against a test device, directly and on another process while
  the object is laid out again. A real printer driver was not used;
- a proportional font, with horizontal scrolling;
- a test build in which each allocation of the class fails in turn: opening
  is refused, layout keeps the previous lines, the next layout recovers.

Limits of this text profile:

- one font and size: headings are bold, level 1 also underlined;
- ISO-8859-1 display: other characters become short equivalents or `?`
  (so Cyrillic, CJK, Arabic and emoji are not readable), and a combining
  accent is dropped;
- links are styled but not active; strikethrough has no mark; images show
  their alternative text;
- code lines longer than 65535 pixels are cut (16-bit line structure);
- a paragraph over 32 MiB or nesting deeper than 128 does not open; otherwise
  memory is the limit, until the class sets a budget of its own;
- empty files have no type in datatypes.library and never reach the class;
- no text search, and clipboard text opens as plain text.

Not tested: a real printer, allocation failure outside the class, and m68k. R0/R1 are advanced, not accepted.

## Graphics ports on hosted AROS (2026-12-19)

Pixman 0.46.4, Cairo 1.18.4 and HarfBuzz 14.5.0 were built with the options of
AROS contrib `918b13c748` (static, without Fontconfig and ICU) and compared
with the same sources on the host, x86-64 only:

| Step | Result |
| --- | --- |
| Pixman | 31 upstream tests pass on both with the same output and checksums; 2 skip themselves on both (they need `mprotect`); `thread-test` and `fence-image-self-test` were not built |
| Cairo | 19 + 19 renderer groups pass; 6 rectangles written to a window and read back are identical, clip region respected (24-bit screen) |
| HarfBuzz, bidi, Unicode | all groups and corpora pass with the same output |
| Together | 11 pictures, 4 of them the full `render.md` page, have identical pixels; same line and span counts; same memory per object |
| Several processes | 8 processes, serialized with a semaphore: 144 of 144 pictures equal to the serial ones |

```
native/ports/build.sh host; native/ports/build.sh aros   # sources in build/ports
native/ports/tests.sh host; native/ports/tests.sh aros
native/ports/run.sh                                      # both sides and comparison
```

Consequences for the class, explained in
[AROS bugs and limitations](aros-bugs-and-limitations.md): share the fonts
among objects, use a larger stack than the layout process has, serialize the
renderer, and detect refused allocations.

Not done: Cairo mutexes and Pixman TLS (C1a-C1c stay open), big-endian, the
renderer inside the class itself, other screen depths.

## Native sequence once SDK and hosted/test targets are available

| Work | Existing gate | Acceptance evidence |
| --- | --- | --- |
| Descriptor and read-only DataTypes/BOOPSI class skeleton | R0/R1 | Install class/descriptor; exercise NewDTObject selection, unrelated files, missing dependency/OOM, dispose; build x86-64 and m68k. Decide GroupID/superclass and original-code license before release. |
| Serialized Cairo → RastPort/native bitmap bridge, font and charset paths | R2/R3/R5 | Match reference viewport, color/alpha/stride and byte order; qualify Unicode/fallback and charset.library/utf8proc.library only where needed; validate resize/busy/scroll and draw clipping. |
| Input and accessible controls | R2/R3/R4/R5 | Bind actual native focus/pointer capture, drag/cancel and timer ticks, button hover and cursor, current destination feedback, keyboard traversal/selection, menu Copy/Copy code, back/forward. Never assume control of MultiView toolbar. |
| Clipboard | R2/R5 | Actual normal Copy and per-block copy from selected/code bytes, device ownership and UTF-8/IFF interoperability (contract to verify, not assumed); copy success feedback only after write succeeds, tests of unavailable device, write failure, empty block, Unicode and another consumer reading it. |
| Internal navigation | R4 | Native scroll to headings and restore after resize; top, missing anchors, duplicate headings, history limits, actual Back/Forward (menu/key or other consumer affordance). Explicitly document slug behavior and accessibility; do not promise exact GitHub behavior. |
| External navigation | R4/R5 | Evaluate optional openurl.library and runtime capability check. Validate URI, opener configuration and parameter handling; explicit user action only, no shell or raw command/ARexx interpolation; browser/mail client as appropriate, errors and missing opener. Never make opening mandatory for rendering. |
| Local navigation and images | R4/R5 | Resolve relative URLs via native DOS locks and trusted document base; test path traversal/assigns/links, no implicit network loads. Define authorized document replacement with the consumer and cross-document Back/Forward (location and fragment, failed open preserves old view and history). Bounded picture DataType decoding with alt fallback and recursion prevention; remote images not fetched automatically. |
| Native robustness and release | R5/R6 | Cancellation/disposal while workers active; multiple independent instances; no global document cache; memory/scroll limits and resource ownership; hosted x86-64 and big-endian m68k test results, package/install and regression checks for existing DataTypes. |

## Independent graphics-port hardening

Do not add speculative upstream patches merely to advance the checklist.
The accepted [C1a Cairo mutex / C1b Pixman TLS / C1c combined gates](research/0002-cairo-charset-unicode.md#8-graphics-port-hardening-roadmap)
and [Pixman P0–P5 plan](research/0003-pixman-tls-concurrency.md#5-qualification-plan-c1b-decomposition)
remain open. Investigate actual AROS Exec synchronization and lifecycle,
global initialization and per-task caches/error cleanup separately; qualify
concurrent multi-object use and expunge/reopen under native testing, with
a serialized baseline before concurrent acceptance. Changes to upstream
Pixman core are not implied: prefer AROS-local backend/configuration fixes,
with upstream submission only if the evidence warrants it. Record any
target on which a gate proves infeasible; restrict the profile instead
of claiming safe concurrency. Maintain endian-neutral contracts throughout.

## Release boundary

A prototype native descriptor/class may precede the full rich renderer and
port hardening. Nothing in this checklist marks any native stage accepted.
Record concrete native commands, versions, logs, images and failures; mark
each original R gate only when its acceptance conditions are met. Cross-
document navigation, real clipboard/openers, complete Unicode layout and
the concurrency qualification are explicitly not shipped in the current
host implementation.
