# markdown.datatype: how the class works

Date: 2026-12-19. Measured on hosted x86-64 AROS only.

| File | Contents |
|---|---|
| `native/markdownclass.c` | BOOPSI methods; the choice between view and text |
| `native/view.c` | the rich view of `cairo` and `bidi`: fonts, stack, serialization |
| `native/gfxview.c` | the view of `native`, on `graphics.library`: [how](native-graphics.md) |
| `native/viewpress.h` | the look of what is held down, the same for both views |
| `native/viewinput.h` | mouse, keys and selection, the same for both views |
| `native/clip.c` | clipboard and IFF FTXT |
| `native/link.c` | links to the web and to mail |
| `native/document.c` | reads another document |
| `native/search.c` | the window that asks what to search for |
| `native/memory.c` | allocation for the class and the libraries, budget |
| `native/libc.c` | runtime functions that must not come from AROS libraries: [why](c-runtime-in-modules.md) |

## View and text

This describes the rich [profiles](build-profiles.md). The view of `native` is
made, replaced and tried again in the same way, but needs neither TrueType fonts
nor 15 bits: [native-graphics.md](native-graphics.md).

A layout makes the view. If it cannot, the superclass shows the document as
text: no font found, memory refused, a screen of fewer than 15 bits, or a side
over 4096 pixels. The next layout tries the view again. The text lines are also
made, when needed, for printing. Nothing lets the user choose a second
renderer.

Fonts come from `FONTS:TrueType`. The variable `MarkdownFonts` names another
directory; `none` turns the view off and exists for the tests. The class brings
no fonts: which ones are there is the system's matter.

- **Primary family:** DejaVu, if all its faces are there (AROS has had the
  regular DejaVu Sans alone since 2026-12-13), else Vera, else the installed
  family with most faces and most of Latin. Headings are the bold face at their
  own sizes, sharing its bytes.
- **Substitutes (U8):** the first time a document has characters the primary
  family lacks, the class reads the small tables of every `.ttf` and `.otf` of
  the directory (characters, weight, slant, family, whether it can shape) and
  groups them into families. Documents in Latin never cause it. It is read
  once per directory; a try that fails for a passing reason (memory, a
  directory or file not there now) keeps nothing and the next document tries
  again. For each
  document it takes up to four families for the characters the primary one
  lacks: each time the one that covers most of what is still missing; on a tie
  the one that can shape, then with more faces, then the smaller. Bold, italic
  and headings come from the substitute's own faces. Up to eight substitute
  families stay loaded, shared by all objects.
- **Cost**, hosted x86-64, [against the commit before](../research/u8-performance/README.md):
  Latin text as before, with 17 % less memory for the fonts; the first document
  with other scripts 460 ms and 0.9 MB more, once, nearly all of it the first
  opening of the 86 font files after booting. Layout, drawing and later objects
  unchanged.
- **With the fonts of the image:** Greek and Cyrillic from Open Sans, Hebrew from
  Bellefair, a display face whose letters look smaller. Nothing there has Arabic,
  Han, Devanagari or emoji: those stay marks.
- `tests/aros/host_view.c` takes the same substitutes on Linux from the same
  directory, through `tools/host_substitutes.h`, so pictures still compare.

## Keyboard

With any client, in the rich view and, for links, when shown as text:

| Trigger (`DTM_TRIGGER`) | Does | MultiView key |
|---|---|---|
| `STM_NEXT_FIELD`, `STM_PREV_FIELD` | outlines the next or previous link or copy button of a code block, in document order, and scrolls to it. From the view when none is outlined there; at the end it starts again | Tab, Shift-Tab |
| `STM_ACTIVATE_FIELD` | follows the link or copies the code | Return |
| `STM_SEARCH` | asks what to [search](#search) for | in the Text menu |
| `STM_SEARCH_NEXT`, `STM_SEARCH_PREV` | the next or previous place; asks if nothing was asked for yet | in the Text menu |
| `STM_RETRACE` | back to the place before the last link followed, outline included, also in the document before; with nothing to return to, a page up | Backspace |

The class announces these seven, and through `DTA_Methods` copy, clear,
write, print and trigger, in the three profiles. It does not pass on
`DTM_SELECT` of `text.datatype`, which does nothing here. A click
takes the outline away.

Shown as text (the contingency of the three profiles), a link is in the
colours of a marked text instead of an outline, and code blocks have no button.
The class draws it over what the superclass drew, as the pens of a line also
fill the rest of its row. A click follows a link if the
pointer moves less than 4 pixels; a drag selects, as before. Sixteen places are
kept to go back to, and after a new layout they lead to the same block. In the
order of Tab a link is one stop, also when it wraps in a table cell beside
another. The places are lost when the display changes between view and text.

### Footnotes

`[^name]` in the text and `[^name]: the note` anywhere else, in the three
profiles and also when shown as text. The mark is a link `[1]`, numbered in the
order of the marks. The notes are a numbered list behind a rule at the end of the
document, each with a link `^` back to its mark, then `^2` and so on if it has
several. They work as every other link: mouse, Tab and Return, and Backspace goes
back to where the reader was. A copy has the marks as they are shown; raw saving
gives the source.

A mark without a note stays as written, and a note without a mark is not shown.
MD4C 0.6.0 takes only text with its emphasis, code and links into a note, on
lines that follow each other: no second paragraph, list or block of code. It also
counts a mark in a table more than once (`ref_id`), so `amdt.c` counts them
itself.

`amdt_options.footnotes` turns them on, apart from `gfm`, as neither
specification has them; `test_conformance.py` checks that the examples of both
give the same model with it.

### Links to the web and to mail

`http`, `https` and `mailto`, in the three profiles, also when shown as text. The
class hands the address to `openurl.library`, looked for at that moment, after a
click or Return on the link and never otherwise. It runs on a process of its own,
as a click arrives on `input.device`, one at a time and for at least a second, so
that a key that repeats opens the link once. If the library is missing, or says
that it could start nothing, a requester tells the user with the address.

We start no shell, but the library does: it puts the address into the command
line of the browser the user chose, and the decoded fields of a `mailto` into that
of the mailer. So `amdt_action_address()` hands on only ASCII of RFC 3986, encodes
`*`, `$`, `|` and whatever else a shell takes for its own, and refuses a `mailto`
that has one of these, encoded or not: a subject ending in `%2A` would open the
quotes around the next field. Quotes, backslashes, control characters, user names
in the address and other schemes were refused before. The limit is 2048
characters.

### Links to other documents

A link such as `other.md`, `drawer/other.md#part` or `../index.md` opens that
document in the same object, in the three profiles, also when shown as text. The
class changes its document, as AmigaGuide does, so any client gets this without
a change; the window title has the new name. Backspace returns to the document
before, at the same place. Sixteen documents are kept, by name and place only:
the file is read again.

The document that is shown goes only when the other is read, parsed and laid
out. If any of that fails it stays, and the title says why: not found, no
Markdown, no name of a file, too long, no memory. If only the heading is missing
the document opens at its start and the title says so.

`amdt_action_path()` makes the name, and never leaves the volume or assign of the
document that has the link:

- the link starts at the drawer of the document, by its name: through `DOCS:x.md`
  it starts at `DOCS:`, and behind a link of the file system at the drawer where
  that link is. `..` above the root is refused;
- `%20` and the like are decoded, but not into `:` or `/`. A name with letters
  beyond ASCII is tried in UTF-8, then in ISO-8859-1;
- links that begin with `/` or name a volume (`RAM:x.md`) are refused, as is any
  file that is not of the type `markdown`. So a document cannot make the machine
  open devices or other programs.

The file is read on a process of its own (`document.c`), since a click arrives on
`input.device`, which must not wait for a disk. One link at a time; while it is
read the pointer is busy. The document goes to the object by `DTM_TRIGGER`, and
the next layout puts it in place under `si_Lock`. Whoever still prints or saves
the old one keeps it until the end.

After a click in the rich view the object stays active, and keeps from the
keyboard only what changes the selection: Shift with a cursor key extends it
(from the click or from a word or text selected with the mouse), Ctrl-A or
right Amiga-A selects everything. Every other key ends the activity and goes
to the window, so scrolling, Tab and the menu keys work as before. A selection
made with keys goes to the clipboard only by an explicit copy.

Only the Shift and Ctrl forms were run in MultiView; right Amiga-A was not.

### Local pictures

`![text](drawer/picture.png)` shows the file in its place, in the three
profiles, in paragraphs, lists and table cells. A picture wider than its room is
made smaller, and again after a new layout; it is never made larger. A click on
one that is in a link follows the link. A selection over it copies its
alternative text.

![Local pictures in native, on 16 colours too, and in bidi](images/pictures.png)

- **Names** are made as for [links to other documents](#links-to-other-documents):
  from the drawer of the document, never on another volume. Nothing is fetched
  from the network.
- **What cannot be shown** has its alternative text in a frame: no such file, no
  picture DataType for it, damaged, remote, or too large.
- **Limits**: a file of 16 MB, a picture of 16 million pixels and 16384 on a side,
  and in both cases a third of the free memory. The size is read from the first
  bytes of PNG, GIF, BMP, ILBM and JPEG files, before their DataType takes any
  memory. For other formats only the limit of the file holds before that.
- **Loading** is done by a process, one picture after another (`picture.c`), when
  the document is already on the window. A layout takes in what has come, every
  three seconds and at the end; the text at the top of the window stays there. A
  copy no wider than the screen is kept, in ARGB, and each row is made in the
  size asked for when it is drawn. When shown as text nothing is loaded.
- **`native` on screens of less than 15 bits** draws with 8 to 216 colours, by the
  depth of the screen, that it asks the system for, and an ordered pattern for
  what is between.
- **Not done**: animations (the first picture), a title over the picture, and
  transparency over another background than that of the page: in `native` the
  part of a table head behind it is white.

### What the user is told

In the window title, which a DataType sets with `DTA_Title`, and the same in the
three profiles:

| When | Title |
|---|---|
| nothing else to say | the name; with characters that no font has, `x.md: 2 characters have no glyph` |
| a link is in focus, under the pointer or held down | `Link: ` and the target as written |
| the same for a code block | `Copy this code` |
| a copy | `Copied 7 characters`, or `Not copied, the clipboard did not take it` |
| a link that is not followed | `Not followed, no heading has this name: #x`, or another reason, with `DisplayBeep()` |

![A link held down, and one that is refused, in the three profiles](images/answers.png)

What happened stays until the next press, key or target. "Copied" comes from the
process that wrote the clip, after the last answer of `clipboard.device`:
`CloseIFF()` sends `CMD_UPDATE` and hides its result, so `ClipText()` looks at the
request itself. That process can end after the object left its window:
`DTM_REMOVEDTOBJECT` makes it silent, and waits if it is speaking. When shown as
text the superclass copies what is marked and says nothing to us, so neither do we.

A target under the pointer has the outline of the keyboard's focus; held down it
is inverted (`COMPLEMENT`), as a gadget with `GADGHCOMP`. Intuition tells only an
active gadget where the pointer is, so this begins with the first click in the
view. As text, a link held down is marked like the one in focus.

## Search

![The window that asks, and what was found, in native and cairo](images/search.png)

MultiView only says "search": the class asks for the text in a small window with
the buttons Next and Previous, Return for the next place and Escape to give up.
What is found is selected and scrolled to with some lines around it, so Copy
copies it. At an end it goes on from the other one, and the title says so; if
the text is nowhere the title says that, with `DisplayBeep()`. The class keeps
the text asked for as long as the object lives.

`amdt_search()` works on the document, not on the screen: it finds across
styles, links and line breaks, but within one block or table cell. A run of white
space is one space; capitals of Latin, Greek and Cyrillic are as small letters,
and typographic quotes and dashes as those of ASCII; accents count. Addresses of
links are not searched. The window gives ISO-8859-1, so what this charset lacks
cannot be asked for.

Shown as text, what is found is marked by us, as the focus of a link is
(`amdt_textrows_parts()` gives the bytes), and copied from the document.

The window belongs to a process of its own (`search.c`), as a method must not
wait for the user. What was asked for goes back to the object as `DTM_TRIGGER`
through `DoDTMethodA()`. A `GadgetInfo` must not be kept for that: Intuition
has one `RastPort` for all of them, and it would draw into the window that used
it last. `DTM_REMOVEDTOBJECT` and `OM_DISPOSE` end the process and wait for it.

## Clipboard and IFF

Copying, with something selected or not, and saving as IFF write one `FTXT`:

| Chunk | Contents |
|---|---|
| `CHRS`, first | ISO-8859-1, for programs that know nothing else. What it lacks becomes a short equivalent (`"`, `...`, `EUR`) or `?` |
| `UTF8` | the same text with every character |

- The text is the one of the document, not of the display: in the order of the
  file also for right-to-left scripts, no line breaks from the window, a tab
  between table cells, one line break between blocks. List marks, rules and
  quote bars are display and are not copied. Addresses of links are not either.
- Code keeps its bytes. Tabs at the start of a line are those of the file; only
  a tab of which a list or a quote takes a part becomes spaces. Line ends
  become a single line feed.
- A document without text leaves the clipboard as it is.
- A raw save without a selection gives the file, byte by byte.

`UTF8` is the name MorphOS uses, and the form that three open pull requests of
AROS write too ([list](upstream-contributions.md#x-text-in-unicode-and-the-markdown-parser)).
No program of the AROS we use reads it yet: Zune's
`BetterString` and `TextEditor` read `CHRS`, and look for `CSET`, which tells
the character set of `CHRS`, but on AROS do nothing with it. So pasting into
the programs of AROS today gives the ISO-8859-1 form (tried: copied in
MultiView, pasted into `SYS:Tools/Editor`, which had every byte of `CHRS`). To put UTF-8 into `CHRS`
would show those programs two wrong characters for each accent.

## Rules

- **Locks:** the object's `si_Lock`, then one semaphore of the class around every
  use of the graphics libraries. Between blocks of a long layout the semaphore
  is offered to others.
- **A drawing that finds `si_Lock` taken** counts itself in `missed` and tries
  once more. Whoever releases the lock compares the counter with the value last
  answered and asks for a new drawing. The counter is never reset, so no
  request is lost; the worst case is one drawing too many.
- **A gesture** belongs to whoever received `GM_GOACTIVE`, view or superclass.
  If the kind of display changes meanwhile, it ends. A new view does not
  inherit it.
- **Without `si_Lock`** only `rich` is read, to choose the path.
- **Memory:** blocks of 64 KB or more are refused if less than an eighth of the
  memory would stay free. A refused allocation invalidates the result.

- **No `DisplayBeep()` in a method.** A method called through Intuition has its
  lock of the gadgets, and `DisplayBeep()` asks for that of the layers;
  `SetWindowTitles()` of the application takes them in the other order, and both
  wait for ever (seen once in eight runs). `Beep()` leaves it to a process.

These follow from reading the code and from tests on one processor. SMP was not
tested; the end of the clipboard process is known not to be safe there.

## Measured

| | 78 units | 4555 units (60 times as long) |
|---|---:|---:|
| Memory of an object, fonts loaded | 158 KB | 3.4 MB |
| Resize until drawn (mostly waiting, see below) | 103 ms | 106 ms |
| One scroll step, drawn | 0.85 ms | 0.95 ms |

Pictures at six states equal those of the host pixel by pixel. Stack used:
27688 to 28992 bytes in five runs.

A resize asked for by a program takes about 100 ms whatever the document: AROS
starts it with the next event of input.device, which may be its timer of 100 ms
([D10](upstream-contributions.md#d-datatypes-and-intuition-aros-core)). The
layout itself, measured in the class with
[`trace.py`](../research/compositor-comparison/trace.py), is in
[renderer-comparison.md](renderer-comparison.md#inside-the-class-again).

## Not done

What a user gets and what is missing, feature by feature, with the order of
work: [functional status](native-next.md#functional-status-audit-of-2026-12-19).
Besides that, drag selection of the client (`DTA_SelectDomain`) has no view of
its own. Not qualified: m68k,
big-endian machines, SMP, and production use while the FreeType defect in
[aros-bugs-and-limitations.md](aros-bugs-and-limitations.md) is open.
