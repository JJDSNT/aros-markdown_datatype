# Remaining implementation and native acceptance checklist

Date: 2026-12-18. This is a work-order checklist for the existing
[R0–R6 roadmap](research/0001-native-markdown-datatype.md#6-initial-qualification-roadmap-proposed),
not a new independent roadmap. Keep R0–R6 as the authoritative acceptance
gates. Do not count host success as a native gate pass. The DataType
remains independent of Sapience, Bellatrix and other application projects.

The architecture, including which renderer ships, is settled in
[architecture.md](architecture.md); the rules for all further work are in
[engineering-guidelines.md](engineering-guidelines.md).

**State on 2026-12-24: the functional scope of the first version is complete**
([list](#functional-work)). **Qualification for production is still pending**: it is
[A5](#what-a5-needs), not begun as a stage. No item under "Later" was begun.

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
| A5 | Portability, robustness and final qualification for production | **pending**: [what it needs](#what-a5-needs) |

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
| m68k: build, run, time, memory and stack of the three profiles | `native`: built, run and measured in an emulator ([figures](renderer-comparison.md#on-m68k)). `cairo` and `bidi`: built and run there with the smallest document, too slow to use; stack and larger documents not measured. No real machine |
| Big-endian: pixels, clipboard, file sizes | what the tests of `native` on emulated m68k cover; the rich profiles and other processors not |
| i386: run | our code compiles for the three profiles; never run |
| Several processors | not run; blocked by the life cycle of the copy process |
| FreeType without memory (F1) | corrected in a local branch; blocks production until it is in the SDK used |
| Choice between the profiles for each system | `native` for classic Amigas; not settled for others |
| Links with real browsers and mailers | tested with a program in their place |
| Printing on a real printer | not run |
| AutoDoc coverage and generator compatibility | **pending**, X1 corrected: [documentation qualification](#autodoc-qualification) |

### AutoDoc qualification

Registered 2026-12-24, owner direction. Documentation task within A5;
does not reopen accepted functional checkpoints.

**Evidence.** Inspection of `main` at
[`67d07c4ff1c8`](https://github.com/JJDSNT/aros-markdown_datatype/commit/67d07c4ff1c8ea1d78977c486a1c028d0b217b56):
73 top-level C/header files in `native/`, `src/` and `include/` had no
AutoDoc-style section blocks found by the scan. The class is described in
[native-class.md](native-class.md), and the actual dispatched methods and
aliases are listed in [native/markdown.conf](../native/markdown.conf).
Existing Markdown manuals and comments are not evidence of generated AutoDoc
coverage. No generated API documentation was qualified in this audit.

The related X1 `TDTM_GETMARKED` AutoDoc is **in the upstream text.datatype
patch**, not in this repository. At the examined
[PR 2900](https://github.com/aros-development-team/AROS/pull/2900) head
`9ff55c5a95090b05cc568aced1a5a84a78013180`, running the unmodified AROS help
generator on the retrieved source text produced `TDTM_GETMARKED.guide`, but
the INPUT and RETURN headings were not recognized; their content appeared
under preceding headings. The recognized forms are INPUTS and RESULT.
Record this for X1 follow-up; no change to that branch or PR without the
owner's specific authorization.

**X1 follow-up, corrected 2026-12-24**, authorized by the owner. The patches of X1
now live here, in [`upstream/text-marked-text`](../upstream/README.md), and the third one
corrects the two headings and the end of the comment, which `gendoc.py` did not
find either: the comment after it came into SEE ALSO. Only the comment
changes. [`research/marked-text/autodoc.py`](../research/marked-text/autodoc.py) runs
the unmodified `gendoc.py` on the patched source: the six sections are recognized, and each has
all of its text and nothing else; without the third patch the same check
finds the defects. The local branch `text-marked-text` has the correction.
**Pending:** PR 2900 does not have it, and waits for the owner's word. The rest
of this qualification, the class's own interface, is not begun.

The shared [aros-sdk AutoDoc guideline](https://github.com/JJDSNT/aros-sdk/blob/main/AUTODOCS.md)
records the generator's exact scope and the qualification method. The examined
`workbench/locale/help/gendoc.py` takes only the first matching block in a C
file. This is specific to the help extractor, not a universal constraint for
every AROS API documentation tool.

**Acceptance:** inventory the class's public methods, aliases, attributes and
supported inherited contracts, separating internal portable-core APIs from
the DataType's public interface; choose the appropriate AutoDoc output tool
and scope; write or adapt documentation in its expected format; generate
into a clean directory and verify complete public coverage, signatures,
sections, ownership/lifetime/concurrency contracts, profile-specific behavior
and cross-references. Preserve a reproducible coverage check, evidence and
any intentional exclusions. Review the X1 formatting separately, without
changing its behavior or publishing an upstream change without approval.
No C code or generator changes made at registration.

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
- The first document with scripts the primary font lacks reads the font
  catalogue: about 465 ms after booting, nearly all of it the first opening of
  each font file. The catalogue stays in memory by the owner's choice
  (2026-12-20); keeping it in a file between boots is a possible later
  optimization, not on the roadmap ([measured](../research/u8-performance/README.md)).

### Pending, as set by the owner on 2026-12-19

| Item | Consequence |
|---|---|
| FreeType when memory runs out | blocks production. Corrected and tested in a [local branch of AROS](upstream-contributions.md#evidence-and-state-of-the-first-items), not sent |
| Life cycle of the copy process with several processors | blocks SMP qualification |
| Run on native i386 | qualification |
| Run on a real m68k machine, and on other big-endian systems | qualification |
| Minimal reproduction of the posixc defect | AROS infrastructure, outside the DataType |
| Smaller stack reserve, if shown to be safe | later optimization; 128 KB until then |

## Functional status (audit of 2026-12-19)

What a user of AROS gets, not what the code could do. Each line was checked in
the source and, where the column "Seen" says so, by using MultiView on hosted
AROS x86-64 with a mouse and a keyboard, in one guest for each profile, with
[functional.md](../tests/fixtures/functional.md). Other systems: nothing is
claimed ([A5](#what-a5-needs)).

| Mark | Meaning |
|---|---|
| **Q** | implemented and qualified on Linux and hosted AROS x86-64 |
| **q** | implemented and works, but not qualified: no automatic test of it on AROS |
| **P** | partly there |
| **E** | only in the portable engine; the user of AROS does not have it |
| **-** | not implemented |
| **x** | not in this profile because its engine has no means for it: text in one 8-bit font |
| **B** | blocked or damaged by a defect or limit of AROS or of a library |

"Engine" is the portable code; `native`, `cairo` and `bidi` are the class as
installed. Gates are those of
[research 0001](research/0001-native-markdown-datatype.md#6-initial-qualification-roadmap-proposed).
The last column points to the [work list](#functional-work).

### Rendering

| Feature (gate) | Engine | native | cairo | bidi | Evidence and tests | Limits | Work |
|---|---|---|---|---|---|---|---|
| CommonMark 0.31.2 (R2) | Q | Q | Q | Q | 652 of 652 examples; the JSON of `render.md` is the same on AROS | HTML is text | |
| GFM (R4) | P, B | P, B | P, B | P, B | 691 of 703 examples match | 9 gaps of MD4C: a table whose header and rule differ in columns loses content; some automatic links; `~one tilde~` | U15 |
| Headings, paragraphs, bold, italic (R2) | Q | Q | Q | Q | pictures equal to Linux; seen | `native`: one size, bold, level 1 underlined | |
| Struck text (R4) | Q | x | Q | Q | seen | `native`: no mark at all | |
| Lists, nested, ordered, tasks; quotes; rules (R2, R4) | Q | Q | Q | Q | pictures; seen | task boxes are `[x]`, read only | |
| Tables, alignment, wrapped cells (R4) | Q | Q | Q | Q | pictures; seen | | |
| Inline code; blocks with backticks, tildes, indented (R2) | Q | Q | Q | Q | pictures; seen | `native`: no frame; lines cut at 65535 pixels | |
| Language name; colours for C, C++, Java, JavaScript, TypeScript, Python, JSON (R2) | Q | x | Q | Q | pictures; seen | other names are shown without colours, shell and ARexx among them | U13 |
| HTML, inline and blocks (R4) | Q | Q | Q | Q | seen: shown as text, on purpose | never interpreted | |
| Footnotes | Q | Q | Q | Q | `test_amdt`, `notes.h` in both viewers: every mark and way back, with a click and with keys; `documents.sh`: in MultiView, with Backspace and copy, view and text | text only, no blocks inside a note: MD4C 0.6.0 | |
| Admonitions | - | - | - | - | shown as a quote | in neither specification; not read by MD4C 0.6.0 | |

### Selection and clipboard

| Feature (gate) | Engine | native | cairo | bidi | Evidence and tests | Limits | Work |
|---|---|---|---|---|---|---|---|
| Characters, with the mouse, scrolling at the edge (R2) | Q | Q | Q | Q | `run.sh`, `rich.sh`, with a real X pointer; seen | | |
| Word, by double click (R2) | Q | Q | Q | Q | the same; seen | | |
| Line, paragraph | - | - | - | - | | no triple click | U17 |
| With the keyboard | Q | - | Q | Q | `rich.sh`: in MultiView, after a click, Shift with a cursor key; five steps copy five characters, as with the mouse | only after a click in the view: a key never reaches an inactive object. Cursor keys without Shift still scroll | |
| Select all | Q | - | Q | Q | `rich.sh`: Ctrl-A after a click, then Copy, gives byte by byte the FTXT of the whole document | the Select All of MultiView's menu still answers "not supported yet" B: [D12](upstream-contributions.md#d-datatypes-and-intuition-aros-core). Copy with nothing selected takes the whole document | U12 |
| Copy the selection (R2) | Q | P | Q | Q | seen: `CHRS` in ISO-8859-1 and `UTF8` with the original bytes | `native`: ISO-8859-1 with the `text.datatype` of today; Unicode and tabs with [X1](upstream-contributions.md#marked-text-from-the-subclass-x1), proposed, in no image yet ([why](aros-bugs-and-limitations.md#textdatatype-copies-and-saves-only-iso-8859-1-seen)) | U12 |
| Copy the whole document (R2, R5) | Q | Q | Q | Q | `run.sh`, `rich.sh`: the clipboard equals, byte by byte, the FTXT made on the host, with Greek, Hebrew, Arabic, Han and an emoji | [what is copied](native-class.md#clipboard-and-iff) | |
| Copy a code block with its icon (R2) | Q | Q | Q | Q | `rich.sh`, `drawn.sh`; `answers.sh`: "Copied" only when the clipboard took it, and that it did not when it cannot be written | not when shown as text | |
| Order of right-to-left text in copies (R5) | Q | P | Q | Q | seen: a Hebrew line selected from right to left is copied in the order of the file | `native`: `?` in a mouse selection | U12 |
| Other programs read it (R5) | | q | q | q | seen: another MultiView opened the copied text | only ISO-8859-1 readers were tried; none that uses `UTF8` is known here | |

### Links

| Feature (gate) | Engine | native | cairo | bidi | Evidence and tests | Limits | Work |
|---|---|---|---|---|---|---|---|
| Inside the document, with the mouse (R4) | Q | Q | Q | Q | `rich.sh`, `run.sh`; seen | | |
| Back and forward, to the earlier position (R4) | Q | P | P | P | `rich.sh`: Backspace returns to the same picture, outline included; with nothing to return to, a page up | MultiView has no key for "forward"; the engine has none either | |
| Next link, open link, with the keyboard (R4) | Q | Q | Q | Q | `test_bidi_viewer`: every link and copy button in both directions and around, in tables and lists, a link that wraps, an empty link skipped; `rich.sh`: Tab to a link that scrolls, Return follows it, Shift-Tab and Tab, Tab after a selection. As text, `run.sh`: the same, links in table cells, a new layout before going back | | |
| External addresses (R4) | Q | Q | Q | Q | `test_interaction`: what is handed on and what is refused; `links.sh`, view and text: by key and by click, each once, a requester without the library | which program opens is the matter of `Prefs/OpenURL`; the library also reports success when the program it names does not exist | |
| Another document, `other.md`, `other.md#part` (R4) | Q | Q | Q | Q | `test_interaction`: names made and refused; `documents.sh`, view and text: at the heading, back to the same picture, through an assign, a drawer, `..` and a link of the file system, five kinds of failure | the file must be of the type `markdown`; other types are not handed to MultiView | |
| Unknown schemes, bad targets (R4, R5) | Q | Q | Q | Q | `answers.sh`, view and text: not followed, and the window title says why | | |
| Pointer, pressed state, target of a link | Q | Q | Q | Q | `answers.sh`: outlined and named in the window title under the pointer, inverted while held down | under the pointer only after a first click in the view: Intuition gives an inactive gadget no movements; not when shown as text | |

### Pictures and outside resources

| Feature (gate) | Engine | native | cairo | bidi | Evidence and tests | Limits | Work |
|---|---|---|---|---|---|---|---|
| Alternative text (R4) | Q | Q | Q | Q | `local.sh`, `test_plain`, `test_bidi_page`: in a frame, where there is no picture | not framed in the text contingency | |
| Local and relative pictures (R4) | Q | Q | Q | Q | `local.sh`: PNG, GIF and BMP counted pixel by pixel, in a cell, as a link, transparent, narrower after a new layout, in a second document and back; opened and closed 22 times; `native` also on m68k with 16 colours | not when shown as text; no animation; [limits](native-class.md#local-pictures) | |
| Remote pictures (R4) | x | x | x | x | seen | never fetched by itself: the privacy rule of research 0001 | |
| Missing, damaged or huge picture | Q | Q | Q | Q | `local.sh`: alternative text in a frame, the huge one refused by its header | | |

### Presentation and use

| Feature (gate) | Engine | native | cairo | bidi | Evidence and tests | Limits | Work |
|---|---|---|---|---|---|---|---|
| Scrolling, both directions; wheel; cursor, page, Home, End (R2) | Q | Q | Q | Q | `rich.sh`: Down and Home in MultiView before a click, while the object is active and after a copy; wheel, space and Page Down seen | the keys are those of MultiView | |
| New layout when the window changes (R2) | Q | Q | Q | Q | `rich.sh`, `run.sh` | | |
| Search (R5) | Q | Q | Q | Q | `search.sh`: 12 of 12 on x86-64 | in ISO-8859-1 only; [D6](upstream-contributions.md#d-datatypes-and-intuition-aros-core): `text.datatype` itself has none | |
| Greek, Cyrillic, Hebrew, Arabic (R5) | Q | x | Q | Q | `rich.sh`: with the fonts of the image, marks for Greek 15 to 0, Cyrillic 12 to 0, Hebrew 8 to 0; pictures of the class equal those of the host with the same substitutes | Arabic: no installed font has it, so marks. Hebrew comes from Bellefair, a display face. `cairo` marks right-to-left scripts by design | |
| CJK, Devanagari, emoji (R5) | Q | x | P | P | `rich.sh`: Han stays marks with the fonts of the image | the class takes any installed font that has them; the image has none. Colour emoji: not done | U9 |
| Characters without a glyph (R5) | Q | Q | Q | Q | seen: marks, one for each; `answers.sh`: their number in the window title | | |
| Choice of font, size, colours | P | P | - | - | `run.sh` (font of the text) | MultiView can set the font of the text profile; the rich view has fixed sizes and colours | U10 |

### Native integration

| Feature (gate) | Engine | native | cairo | bidi | Evidence and tests | Limits | Work |
|---|---|---|---|---|---|---|---|
| Recognition by name (R1) | | Q | Q | Q | 28 files in `detection.py` | `.md`, `.markdown`; an empty file has no type (B, D4); text from the clipboard is never Markdown | |
| MultiView (R2) | | Q | Q | Q | `run.sh`, `rich.sh`; seen | | |
| Raw save (R2) | | Q | Q | Q | equal to the source | | |
| IFF save of the whole document (R2) | | Q | Q | Q | `run.sh`, `rich.sh`: equal to the FTXT made on the host | | |
| Printing (R2) | | P | P | P | `run.sh`, with a device of the test | plain text, ISO-8859-1; no real printer was ever used; `PrintDTObjectA()` crashes (B, D1) | U11 |
| Methods and attributes told to clients (R1) | | Q | Q | Q | `rich.sh`, `run.sh`: MultiView uses the four triggers | | |
| Life cycle, several objects, refused memory, expunge (R5) | Q | Q | Q | Q | `run.sh`, `rich.sh` | B: FreeType without memory; copying with several processors | A5 |
| Use inside other programs | E | q | q | q | `dtview` of the tests is such a client | from a file or the clipboard only: `datatypes.library` has no source in memory | U16 |

### Functional work

Effort: S is one subject in one file, M several files and their tests, L a new
part. "First release" is the smallest set with which the product does what
research 0001 asked of it for a reader of documents.

**For the first functionally complete release: complete since 2026-12-24**

| Id | Work | Effort | Depends on | Accepted when |
|---|---|---|---|---|
| U1 | Whole document copied and saved as IFF with the `UTF8` chunk, in the three profiles; indentation of code kept | S | | **done 2026-12-19** |
| U2, U12 | Keyboard: focus, links, back; selection and Select All in the rich view | M | | **done 2026-12-20** for `cairo` and `bidi`, [how](native-class.md#keyboard). Open: forward, which no client asks for; Select All from MultiView's menu (D12) |
| U8 | Fonts already installed used as substitutes for one another | M | | **done 2026-12-20**, [how](native-class.md#view-and-text): Greek and Cyrillic drawn in `bidi` and `cairo`, Hebrew in `bidi`, with the fonts of the image. Latin text costs what it did; the first document with other scripts 460 ms and 0.9 MB more, once ([measured](../research/u8-performance/README.md)) |
| U18 | Links and navigation in `native`: a link inside the document followed with the mouse, Tab, Shift-Tab, Return and Backspace, with the engine `native` already has and the drawing of `text.datatype` | M | | **done 2026-12-24**, [how](native-class.md#keyboard), also for the text contingency of `cairo` and `bidi`: in MultiView Tab shows a link, also when it must scroll; Return follows it; Backspace returns to the exact place; a click follows it |
| U19 | `native` drawn with `graphics.library` and system fonts: heading sizes, tables, code backgrounds, spacing | L | the figures of m68k; [approved](native-graphics.md) on 2026-12-24 | **closed 2026-12-24**: results accepted by the owner. [Pictures and checks](native-graphics.md) |
| U3 | External links through `openurl.library` | M | | **done 2026-12-24**, [how](native-class.md#links-to-the-web-and-to-mail): only after a click or Return; `http`, `https`, `mailto`; address checked; without the library the user is told and nothing else changes |
| U4 | Answers to the user: pointer or colour over a link, target shown, pressed state, code copied, link refused and why, number of characters without a glyph | M | | **done 2026-12-24**, [how](native-class.md#what-the-user-is-told): each is visible in a MultiView picture; "copied" only after the clipboard accepted it |
| U5 | Relative links to documents and parts of them, with the way back between documents | L | | **done 2026-12-24**, [how](native-class.md#links-to-other-documents): `other.md#second` opens at the heading; back returns to the document and position; a document that fails to open leaves the old one; volumes, assigns, `/` and links tested |
| U6 | Local pictures through the picture DataTypes, with a limit of size and alternative text in a frame | L | | **done 2026-12-24**, [how](native-class.md#local-pictures): drawn in their place, also after a new layout; missing, damaged and huge files show the alternative text; nothing is fetched from the network |
| U7 | Search in the view, over the three commands MultiView already has | M | | **done 2026-12-24**, [how](native-class.md#search): finds across styles and lines, scrolls to it and selects it, next and previous, also when shown as text |
| U14 | Footnotes, through `MD_FLAG_FOOTNOTES` of MD4C 0.6.0 | M | U18 for `native` | **done 2026-12-24**, [how](native-class.md#footnotes): `[^1]` is drawn as a mark and the notes at the end; both ways with mouse and keys, also Backspace; copies and saves keep the text; the examples of the specifications give the same model |

**Later**

| Id | Work | Effort | Why it can wait |
|---|---|---|---|
| U9 | Substitute fonts for CJK and Indic scripts; colour emoji | M, L | needs fonts of many MB that AROS does not have |
| U10 | Sizes, colours and fonts chosen by the user, or taken from the screen | M | readable as it is |
| U11 | Printing of the rich view; a real printer | L | text printing is there. A test with a real driver belongs to A5 |
| U17 | Selection by line and paragraph, with the mouse | S | characters and words are there |
| U13 | Colours for shell, ARexx, assembler and others | S each | shown without colours |
| U15 | The gaps of MD4C in GFM | M | upstream, first in MD4C. The loss of table content is the first of them |
| U16 | Source in memory, text added to an open document | L | no client has asked; `datatypes.library` would have to change |
| | Ideas noted while the above was made, not planned: a relative link to a file that is no Markdown, opened by the program for its type; a link to a name with a volume | | refused for now, and the user is told why |
| | Ideas noted with the pictures, not planned: transparency over the background of a table head in `native`; animated GIF | | seldom seen |

Not planned, on purpose: running or interpreting HTML, fetching anything by
itself, editing.

**Decided by the owner, 2026-12-19**

- No font is delivered with the DataType, nor as a package beside it.
- The class itself changes its document when a link leads to another, with
  AmigaGuide as the reference (U5).
- Local pictures belong to the first release, as its last item, and may be
  postponed. Remote ones need a written policy first.
- `native` is not left without clipboard, search, links or navigation merely
  because its engine is simpler.

Order: U1, then U2 with U12, U8, U18, U19, U3, U4, U7, U5, U6, U14 (U18 and U14 added on 2026-12-20).

**Decided by the owner on 2026-12-20**

1. U8: the class chooses by itself among the fonts *already installed*, by the
   characters they have, their regular, bold and italic faces, and whether they
   can shape the script; loaded fonts are shared and the cost is measured. No
   font in the product, no extra package, nothing that installs fonts. To keep in
   mind: since 2026-12-13 AROS has DejaVu Sans, but the regular face alone, so a
   whole family comes first and the others are substitutes.
2. (Replaced on 2026-12-24, below.) `native` gets no selection of its own while X1 is considered
   ([state](upstream-contributions.md#marked-text-from-the-subclass-x1)).
3. MD4C becomes a common dependency in contrib, static, by `%fetch`
   ([state](upstream-contributions.md#md4c-as-a-port-x6)).
4. `md4a.datatype` and this class are complementary: no joining, replacing or
   sharing of code without an evaluation and permission
   ([comparison](comparison-md4a.md)).
5. Nothing is proposed, commented or changed in AROS, contrib or MD4C without the
   owner's word for that one thing. One comment was published, on 2847.
6. Two items join the first release, after comparing with `md4a.datatype`: U18,
   links and navigation in `native`, right after U8; and footnotes (U14), already
   planned, moved from "later" to its end. Its note also leads back to where it
   was referred to.
7. Licence: MIT for the code of the project; MPL 1.1 chosen for Cairo and FTL for
   FreeType ([notices](../THIRD-PARTY-NOTICES.md)). Publishing to this
   repository is allowed; anything for AROS or other projects still needs the
   owner's word each time.

### Decided by the owner on 2026-12-24

1. `native` grows from a text contingency into a view that looks good on classic
   Amigas, by the graphics of the system: `graphics.library` and system fonts,
   still without Cairo, Pixman, HarfBuzz and FreeType. The three profiles stay.
2. The text of `text.datatype` stays as the contingency.
3. First scope: heading sizes, tables with borders, alignment and good columns,
   backgrounds for code, spacing, and everything `native` does now kept.
4. The work is original and reuses the layout and interaction there are.
   `md4a.datatype` is a reference for looks, speed and memory, not a source.
   Goal: looks comparable or better, speed at least equal, memory as now.
5. The reference machine for m68k is the A3000 with a 68030 and a screen of at
   least 15 bits, measured with `dtview cost` and the documents of x86-64.
6. Before it starts: the rich profiles on m68k explained, `native`,
   `ascii.datatype` and `md4a.datatype` measured, and the
   [architecture and steps](native-graphics.md) accepted.

It comes before U3. The table of [profiles](build-profiles.md) changes when it
is done.

**Put off, so that U19 goes on** (owner, 2026-12-24). None of them blocks it:

- m68k: the stack of the rich profiles and their figures with the two larger
  documents; `TARGET=m68k tests/aros/run.sh` to its end; the figures in
  [build-profiles](build-profiles.md) and the state of m68k in the README.
- `native/atomics.c`: its `__sync_*` part goes when AROS pull request 2901 is in
  the central SDK.
- The text contingency has no space between the rows of a table.
- `run.sh`, "layout keeps the old lines": it counts the free memory of the whole
  system, which moves by -1.6 to 4.2 KB with the same code; the limit is 4 KB, so it
  fails now and then.

**Decisions open**

1. When to propose the MD4C port, and after which other branches. X1 was proposed
   on 2026-12-24 ([2900](https://github.com/aros-development-team/AROS/pull/2900)).

### What "done" means

Five separate questions. None of them alone makes the product ready.

| Question | Answer today |
|---|---|
| Architecture | settled: one DataType, three profiles, one compositor of the rich view (A1 to A4) |
| Functions | **complete for the first version** (2026-12-24); what is left is under "Later" above |
| Platforms | Linux and hosted AROS x86-64; `native` also on emulated m68k. The rest is pending (A5) |
| Robustness in production | **pending (A5)**, blocked by FreeType without memory (F1 of the [upstream inventory](upstream-contributions.md#f-freetype-in-aros)) and by copying with several processors |
| Contributions upstream | X1 is open as 2900, the rest is not sent. No function of the first release is blocked by one; D6 and D12 limit search of other types and Select All |

The gates, by the same evidence: R1 and R2 are met on hosted x86-64 but for the
m68k build and the empty file; R3 and R4 are met;
R5 lacks big-endian, and the rest is in the tables; R6 is not begun.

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
each original R gate only when its acceptance conditions are met. The functions
of the first version are there; the qualification for production, concurrency
included, is not ([A5](#what-a5-needs)).
