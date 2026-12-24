# markdown.datatype for AROS

A native, read-only DataType that lets MultiView, and any other program that
uses `datatypes.library`, show Markdown documents: no browser, no temporary
HTML, no external viewer. The source bytes are never changed.

![A Markdown document in MultiView, bidi profile, hosted AROS x86-64](docs/images/multiview-bidi.png)

## Status

**The functions of the first version are complete. Qualification for production
is still pending** ([A5](docs/native-next.md#what-a5-needs)), so this is experimental.
Qualified on Linux (the portable core) and on hosted AROS
x86-64. `native` also runs on m68k, in an emulator only
([figures](docs/renderer-comparison.md#on-m68k)). Nothing is claimed for real
Amigas, native i386 or several processors. Not ready for
production: FreeType on AROS can crash when memory runs out, and its source
shows a risk when several processes use it at once
([open issues](docs/aros-bugs-and-limitations.md)).

What works today, in MultiView on hosted AROS x86-64, with automatic tests
(† in the rich profiles only, ‡ in `bidi` only; see [profiles](#profiles)):

- CommonMark 0.31.2 (652 of 652 examples) and the GFM extensions MD4C reads
  (691 of 703 examples): headings, emphasis, lists, tasks, quotes, rules,
  tables with alignment and wrapped cells, code blocks, inline code.
- Heading sizes, code on its own background, struck text, and colours † for C, C++, Java,
  JavaScript, TypeScript, Python and JSON code.
- Greek and Cyrillic †, Hebrew and text in both directions ‡, with the fonts
  already installed: the class brings none. A character no installed font
  has is shown as a visible mark †, never as a wrong glyph.
- Links inside the document, with the mouse or the keyboard (Tab, Return), and
  back with Backspace.
- The window title tells the target of a link, why one is not followed, what was
  copied, and how many characters have no glyph.
- Footnotes: `[^name]` becomes a numbered mark that leads to the note at the end,
  and the note leads back.
- Links to other Markdown documents and their headings, in the same window, and
  back.
- Links to web addresses and mail, through `openurl.library` if it is installed.
- Local pictures, in every format that has a picture DataType, made smaller where
  the window is narrow. What cannot be shown leaves its alternative text in a
  frame.
- Search from MultiView's Text menu, across styles and lines, forward and back.
- Selection with the mouse and the keyboard, select all. Copy to the clipboard as
  IFF FTXT with the original UTF-8; copy a code block with its button. (Where a
  document falls back to text: the mouse only, and ISO-8859-1.)
- Scrolling, resizing, raw and IFF saving.

Remote pictures are never fetched by the class: their alternative text is shown.

![A Christmas greeting with a local picture in MultiView, bidi profile](docs/images/christmas.png)

A greeting with a local picture, December 2026:
[the document](docs/examples/christmas.md), to open on your own AROS.

The [functional status](docs/native-next.md#functional-status-audit-of-2026-12-19)
lists every feature by profile, with its evidence and limits.

## Profiles

One source; the profile is chosen when the class is built.

| Profile | What it shows | Size, x86-64 |
|---|---|---:|
| `native` | a light view on `graphics.library` with the system's fonts, for classic Amigas: ISO-8859-1 | 273 KB |
| `cairo` | the rich view, left-to-right scripts | 3.5 MB |
| `bidi` (default) | the rich view, both directions | 3.6 MB |

All fall back to the text of `text.datatype` when they cannot draw: not enough
memory and, in the rich profiles, a screen of fewer than 15 bits or no TrueType
fonts.
[Details](docs/build-profiles.md).

![native on an emulated A3000 with two fonts, beside md4a.datatype](docs/images/native-md4a-a3000.png)

Left and middle: `native` on an emulated Amiga 3000, with `topaz` and `arial`.
Right: [`md4a.datatype`](docs/comparison-md4a.md), another Markdown class
([function by function, and measured](docs/comparison-md4a.md)).

## Installing

No release is published yet; build the class as below.

1. Copy `markdown.datatype` to `SYS:Classes/DataTypes/` and the descriptor
   `Markdown` to `DEVS:DataTypes/`.
2. Run `AddDataTypes REFRESH`, or reboot.

Files named `.md` or `.markdown` are recognised. The rich profiles take fonts
from `FONTS:TrueType` (the variable `MarkdownFonts` names another directory):
DejaVu or Vera when present, other installed families for scripts those lack.

## Building and testing

The portable core builds and is tested on Linux with no AROS SDK:

```sh
make deps && make test      # also: make sanitize
```

The class needs an AROS SDK (the cross compiler, `genmodule`, `createdtdesc`);
their paths are variables at the top of [native/Makefile](native/Makefile).

```sh
make -f native/Makefile PROFILE=native     # after make deps
native/ports/build.sh aros                 # once, for cairo and bidi
make -f native/Makefile PROFILE=bidi
tests/qualify.sh                           # every profile, Linux and hosted AROS
```

## Documentation

- [How the class works](docs/native-class.md) and its [architecture](docs/architecture.md)
- [Functional status and roadmap](docs/native-next.md)
- [Build profiles and qualified scope](docs/build-profiles.md)
- [Comparison with md4a](docs/comparison-md4a.md), the other Markdown DataType for AROS
- [AROS bugs and limitations met](docs/aros-bugs-and-limitations.md) and [proposed upstream contributions](docs/upstream-contributions.md)
- [Engineering guidelines](docs/engineering-guidelines.md)
- [Development history](docs/development-history.md): research, portable checkpoints, Unicode qualification

## Licence

The code of this project is under the [MIT licence](LICENSE). The module links
third-party libraries statically, each under its own licence: see
[THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md) for them and for what a
distribution of the module must carry.
