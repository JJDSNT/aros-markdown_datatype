# Compared with md4a.datatype (AROS pull request 2847)

Date: 2026-12-20. [Pull request 2847](https://github.com/aros-development-team/AROS/pull/2847)
proposes `md4a.datatype`, another Markdown class for AROS. This compares the
state `34f1049a15` with this project. Its source was read in full. It was also
built here, outside the AROS tree and with a descriptor that takes files by
name, and run in the same guest, window and documents as our class. Nothing of
it is used here.

**Since 2026-12-24 `native` draws by itself**: what the tables below say of it is
of the text it showed until then. [Pictures side by side](native-graphics.md#what-it-looks-like)
and [figures on m68k](renderer-comparison.md#on-m68k).

**In short.** They are two answers to different questions. `md4a` is a small
class for ISO-8859-1 documents, with only AROS beneath it, and it is proposed
for AROS itself. This project is for documents in any script, with graphics
libraries linked in, and lives outside. Our `native` profile is where the two
meet.

## Design

| | `md4a.datatype` | here |
|---|---|---|
| Superclass | `datatypesclass`: draws, selects and prints by itself | `text.datatype`; the rich view draws by itself, `native` leaves it to the superclass |
| Parser | MD4C `master` `f9e5eb2`, copied into the tree | MD4C 0.6.0, fetched and checked |
| Needs | AROS, MD4C, `cybergraphics.library` for pictures | the same for `native`; Cairo, HarfBuzz, FreeType, Pixman, SheenBidi and libunibreak linked into the rich profiles |
| Model | a list of events with text in ISO-8859-1; the file is kept as well | a tree over the original UTF-8 |
| Drawing | `Text()` into a bitmap of the whole view, each time | own pixels; a scroll moves what is there |
| Code written for it | about 2200 lines | about 10,300 lines |
| Module | 162 KB | `native` 174 KB, rich 3.0 MB of code |

## Function

| | `md4a.datatype` | here, rich | here, `native` |
|---|---|---|---|
| CommonMark, GFM | what MD4C gives. Raw HTML is shown as text. Same parser, so the same limits; the examples were not run through the class | 691 of 703 examples, the rest listed | the same |
| Characters shown | ISO-8859-1, else `?` | every script for which **an installed font** has glyphs, else `?`; right to left in `bidi`. With the fonts of our image: Latin, Greek, Cyrillic, Hebrew | ISO-8859-1, else an equivalent or `?` |
| Headings, tables | real sizes; columns by contents, cells wrap | the same | bold and underline; columns as text |
| Colours in code | no | yes | no |
| Selection | a rectangle, with the Mark command of the viewer | text, with the mouse | the superclass's |
| Copying | `CHRS`; tabs become four spaces | `CHRS` and `UTF8`, tabs kept | the same; a mouse selection only ISO-8859-1 until [X1](upstream-contributions.md#marked-text-from-the-subclass-x1) is in AROS |
| Saving | not implemented | raw and IFF | raw and IFF |
| Links inside the document | yes, to headings in ASCII | yes, any script | not yet (U18) |
| Footnotes | **yes, with links** | not yet (U14) | not yet (U14) |
| Pictures | **yes**: BMP of 24 bits, up to 8 | not yet (U6) | no |
| Keyboard | no | Tab to links and code, Return, back; Shift to select, Ctrl-A | no |
| Printing | plain text | plain text | plain text |
| Found by | contents, through a checker | name: `.md`, `.markdown` | the same |

## One cause at a time

The same documents, window and guest, and the same descriptor for both classes,
once as `DTF_ASCII` and once as `DTF_BINARY`
([run.sh](../research/class-comparison/run.sh)). `latin` is Portuguese with a
Makefile recipe, `mixed` adds a line in five other scripts, `world` has almost no
Latin letters.

| Cause | `md4a.datatype` | here, `bidi` |
|---|---|---|
| **Descriptor**, `DTF_ASCII`: `world` | `binary.datatype` opens it | **the same**: `binary.datatype` |
| **Descriptor**, `DTF_BINARY`: all three | refused: its loader asks for `DTF_ASCII` as well | opens all three |
| **Recognition**, by contents | 437 of 18,996 other files taken | none: by name, so a Markdown file without the suffix is not found |
| **Unicode, kept**: `mixed`, `world` | `?` in `CHRS` (`world` with a test build without that check) | `?` in `CHRS`, every character in `UTF8` |
| **Tabs**, the recipe in `latin` | four spaces | the tab |
| **Drawing**, fonts as installed | `?` for the five scripts | at the time also `?`. Since U8: Greek, Cyrillic and Hebrew drawn; Arabic and Han, which no font of the image has, marks in grey |

So the hexadecimal dump is the descriptor's doing and happens to any class; the
lost letters are the class's. In drawing, our class could do more but did not
show it with a plain installation; U8, the choice among installed fonts, has done
that since.

## Measured

Hosted x86-64, `dtview cost`, one guest at a time. `resize` includes up to
100 ms that AROS waits itself ([D10](upstream-contributions.md#d-datatypes-and-intuition-aros-core)).

| Document | | Memory | Resize | One scroll step |
|---|---|---|---|---|
| `render.md`, 1.7 KB | `md4a` | 70 KB | 216 ms | 58 ms |
| | `native` | 43 KB | 101 ms | 5.5 ms |
| | `bidi` | 129 KB | 103 ms | 1.0 ms |
| `portable-bidi-wrap.md`, 9.8 KB | `md4a` | 348 KB | 361 ms | 191 ms |
| | `native` | 120 KB | 102 ms | 11 ms |
| | `bidi` | 211 KB | 100 ms | 1.1 ms |
| `big.md` | `md4a` | 3.20 MB | 210 ms | 59 ms |
| | `native` | 2.50 MB | 103 ms | 13 ms |
| | `bidi` | 3.26 MB | 102 ms | 1.0 ms |

It opens its outline fonts in eight sizes and paints the whole view with one
`Text()` for each word, and `Text()` is slow with such fonts on the hosted
system ([D11](upstream-contributions.md#d-datatypes-and-intuition-aros-core)). On other systems
the difference may be much smaller. Loading, using and expunging it six times
loses nothing.

**Two observations useful to its author**

1. **UTF-8 that is mostly not Latin opens as a hexadecimal dump.** The
   descriptor says `DTF_ASCII`. AROS counts a file as ASCII only when more than
   three quarters of its first bytes are, so such a file never reaches the
   descriptor (seen: a document with Greek, Hebrew, Arabic and Han opened in
   `binary.datatype`). Ours says `DTF_BINARY`, which AROS also asks for text.
   Seen later: for `md4a` the descriptor alone is not enough, as
   `LoadDocument()` refuses any other type. Our comment on the pull request does
   not say that.
2. **Recognition.** Its function, given the first 4096 bytes of the text files
   of our AROS image, takes 437 of 18,996 that are not Markdown. 381 are C++
   headers of the SDK; others are configuration files of AROSTCP and help
   texts. That agrees with the review. All 39 documents of ours are taken.

## Portability, tests, maturity

| | `md4a.datatype` | here |
|---|---|---|
| Run on | i386 (QEMU), by its author; x86-64 here, for this comparison | x86-64 hosted; i386 compiled only |
| m68k, big-endian, SMP | not stated; no descriptor on m68k | not run |
| Tests | none in the pull request | core, conformance, pictures against the host, refused memory, leaks, sanitizers |
| State | under review, changes required | published, not proposed to AROS |

## What could be shared

Without joining the two projects:

| What | Who gains |
|---|---|
| One recipe that fetches MD4C, [prepared](upstream-contributions.md#md4c-as-a-port-x6); its review asks for that | both, and any later user |
| Examples for detection: files that are Markdown and files that are not | both |
| The conformance examples and their runner, which need only the parser | both |
| `CHRS` with `UTF8` on the clipboard, as pull requests 1909, 2156 and 2158 do | every program |
| The order of work for pictures: any picture class, limits from its header | us, from its review |

If both were installed, the priority of the descriptors decides: ours is 3, its
is 0, so `.md` files would open with ours and unnamed Markdown with `md4a`.
That is a reasonable division and needs no change.

## What was said, and the rules

These results were offered in
[a comment](https://github.com/aros-development-team/AROS/pull/2847#issuecomment-7892645888)
on 2026-12-20, with the owner's approval. Decided by the owner: the two are treated
as complementary; no joining, replacing or sharing of code without an evaluation
and permission first; nothing more is written there, changed or removed without it.
The code of this repository is under the MIT licence since 2026-12-20; the
libraries it links keep their own ([notices](../THIRD-PARTY-NOTICES.md)).
