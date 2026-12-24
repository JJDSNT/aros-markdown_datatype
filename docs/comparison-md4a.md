# Compared with md4a.datatype (AROS pull request 2847)

Date: 2026-12-24; first written on 2026-12-20. [Pull request 2847](https://github.com/aros-development-team/AROS/pull/2847)
proposes `md4a.datatype`, another Markdown class for AROS. This compares its
state `34f1049a15`, still the latest on 2026-12-24, with this project. Its source
was read in full. It was also built here, outside the AROS tree and with a
descriptor that takes files by name, and run in the same guests, window and
documents as our class. Nothing of it is used here.

**In short.** `md4a` is a small class with only AROS beneath it, for ISO-8859-1
documents, and is proposed for AROS itself. This project covers the same ground
with its `native` profile, also with only AROS beneath it, and adds two rich
profiles for documents in other scripts, with graphics libraries linked in. Since
the first version of this page `native` draws by itself, and links, search,
pictures and footnotes were added: the functional scope of its first version is
complete, but its qualification for production is
[still pending](native-next.md#what-a5-needs).

![native with topaz, native with arial, md4a.datatype](images/native-md4a-a3000.png)

An emulated A3000, the same document and window: `native` with `topaz`, with
`arial`, and `md4a.datatype`. [More pictures](native-graphics.md#what-it-looks-like).

## Design

| | `md4a.datatype` | here |
|---|---|---|
| Superclass | `datatypesclass`: draws, selects and prints by itself | `text.datatype`: every profile draws by itself, and leaves printing to it, and the display when a view is not possible |
| Parser | MD4C `master` `f9e5eb2`, copied into the tree | MD4C 0.6.0 with one correction from its `master`, fetched and checked |
| Needs | AROS and MD4C | the same for `native`; Cairo, HarfBuzz, FreeType, Pixman, SheenBidi and libunibreak linked into the rich profiles |
| Model | a list of events with text in ISO-8859-1; the file is kept as well | a tree over the original UTF-8 |
| Drawing | `Text()` into a bitmap of the whole view, each time | a scroll moves what is there and draws the strip that appears |
| Code written for it | about 2200 lines | about 19,300 lines, the three profiles together |
| Code and data, x86-64 | 158 KB | `native` 273 KB, rich 3.5 and 3.6 MB |

## Function

| | `md4a.datatype` | here, rich | here, `native` |
|---|---|---|---|
| CommonMark, GFM | what MD4C gives. Raw HTML is shown as text. Same parser, so the same limits; the examples were not run through the class | 691 of 703 examples, the rest listed | the same |
| Characters shown | ISO-8859-1, else `?` | every script for which **an installed font** has glyphs, else a visible mark; right to left in `bidi`. With the fonts of our image: Latin, Greek, Cyrillic, Hebrew | ISO-8859-1, else an equivalent or `?` |
| Headings, tables | real sizes; columns by contents, cells wrap | the same | the same, with the sizes the system's fonts have |
| Colours in code | no | yes | no |
| Selection | **a rectangle**, with the Mark command of the viewer | text, with the mouse and the keyboard | the same |
| Copying | `CHRS`; tabs become four spaces | `CHRS` and `UTF8`, tabs kept; a code block with its button | the same |
| Saving | not implemented | raw and IFF | raw and IFF |
| Links inside the document | yes, to headings in ASCII | yes, any script, and back | the same |
| Footnotes | yes, from the mark to the note | both ways | both ways |
| Links to other documents | no | yes, in the same window, and back | the same |
| Links to the web and mail | no | yes, through `openurl.library` | the same |
| Local pictures | BMP of 24 bits; up to 8, a side up to 1024; not in tables | every format with a picture DataType; 16 million pixels in each | the same |
| Pictures with few colours | an outline and the caption | text contingency below 15 bits | dithered to pens of the screen |
| Search | no | yes, in MultiView's Text menu | the same |
| Keyboard | no | Tab to links and code, Return, back; Shift to select, Ctrl-A | the same |
| Printing | plain text | plain text | plain text |
| Found by | **contents**, through a checker; not on m68k | name: `.md`, `.markdown` | the same |

## One cause at a time

The same documents, window and guest, and the same descriptor for both classes,
once as `DTF_ASCII` and once as `DTF_BINARY`, on 2026-12-20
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
| **Drawing**, fonts as installed | `?` for the five scripts | at the time also `?`. Now: Greek, Cyrillic and Hebrew drawn; Arabic and Han, which no font of the image has, marks in grey |

So the hexadecimal dump is the descriptor's doing and happens to any class; the
lost letters are the class's. In drawing, our class could do more but did not
show it with a plain installation; U8, the choice among installed fonts, has done
that since.

## Measured

Hosted x86-64, 2026-12-24, `dtview cost`, one guest at a
time. `resize` includes up to 100 ms that AROS waits itself ([D10](upstream-contributions.md#d-datatypes-and-intuition-aros-core)).

| Document | | Memory | Resize | One scroll step |
|---|---|---|---|---|
| `render.md`, 1.7 KB | `md4a` | 68 KB | 202 to 259 ms | 53 to 59 ms |
| | `native` | **46 KB** | 105 ms | 12.7 ms |
| | `bidi` | 128 KB | 103 ms | **0.9 ms** |
| `portable-bidi-wrap.md`, 10 KB | `md4a` | 340 KB | 373 to 431 ms | 179 to 183 ms |
| | `native` | **113 KB** | 105 ms | 13.2 ms |
| | `bidi` | 209 KB | 97 ms | **1.2 ms** |
| `big.md`, 100 KB | `md4a` | 3.05 MB | 213 to 246 ms | 56 to 60 ms |
| | `native` | **1.91 MB** | 102 ms | 14.8 ms |
| | `bidi` | 3.21 MB | 95 ms | **1.1 ms** |

`md4a` opens its outline fonts in eight sizes and paints the whole view with one
`Text()` for each word, and `Text()` is slow with such fonts on the hosted
system ([D11](upstream-contributions.md#d-datatypes-and-intuition-aros-core)). On other systems
the difference may be much smaller. Loading, using and expunging it six times
loses nothing.

On an emulated A3000, mean of five drawings; the emulator is optimistic, so only the
comparison counts ([conditions and more figures](renderer-comparison.md#on-m68k),
taken before pictures and footnotes were added):

| Document | | Memory | Layout for a new width | Scroll by a jump |
|---|---|---:|---:|---:|
| `render.md`, 1.7 KB | `md4a` | 92 KB | 0.82 s | 0.30 s |
| | `native` | 43 KB | 0.83 s | 0.06 s |
| `portable-bidi-wrap.md`, 10 KB | `md4a` | 266 KB | 1.72 s | 0.77 s |
| | `native` | 109 KB | 1.06 s | 0.31 s |
| `big.md`, 100 KB | `md4a` | 2230 KB | 5.0 s | 0.36 s |
| | `native` | 1878 KB | 2.9 s | 0.25 s |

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
| Run on | i386 (QEMU), by its author; x86-64 and m68k here, for this comparison | x86-64 hosted; `native` on emulated m68k; i386 compiled only |
| Real Amiga, SMP | not stated; no recognition on m68k | not run |
| Tests | none in the pull request | core, conformance, pictures against the host, use in MultiView, refused memory, leaks, sanitizers |
| State | under review, changes required | functions of the first version complete, qualification for production pending; published, not proposed to AROS |

## What could be shared

Without joining the two projects:

| What | Who gains |
|---|---|
| One recipe that fetches MD4C, [prepared](upstream-contributions.md#md4c-as-a-port-x6); its review asks for that | both, and any later user |
| Examples for detection: files that are Markdown and files that are not | both |
| The conformance examples and their runner, which need only the parser | both |
| `CHRS` with `UTF8` on the clipboard, as pull requests 1909, 2156 and 2158 do | every program |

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
