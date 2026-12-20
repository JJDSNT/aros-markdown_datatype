# markdown.datatype for AROS

A native, read-only DataType that lets MultiView, and any other program that
uses `datatypes.library`, show Markdown documents: no browser, no temporary
HTML, no external viewer. The source bytes are never changed.

![A Markdown document in MultiView, bidi profile, hosted AROS x86-64](docs/images/multiview-bidi.png)

## Status

**Experimental.** Qualified on Linux (the portable core) and on hosted AROS
x86-64 only. Nothing is claimed for other systems: m68k, big-endian machines,
native i386 and several processors have not been run. Not ready for
production: FreeType on AROS can crash when memory runs out, and its source
shows a risk when several processes use it at once
([open issues](docs/aros-bugs-and-limitations.md)).

What works today, in MultiView on hosted AROS x86-64, with automatic tests
(† in the rich profiles only, ‡ in `bidi` only; see [profiles](#profiles)):

- CommonMark 0.31.2 (652 of 652 examples) and the GFM extensions MD4C reads
  (691 of 703 examples): headings, emphasis, lists, tasks, quotes, rules,
  tables with alignment and wrapped cells, code blocks, inline code.
- Heading sizes, framed code, struck text and colours for C, C++, Java,
  JavaScript, TypeScript, Python and JSON code †.
- Greek and Cyrillic †, Hebrew and text in both directions ‡, with the fonts
  already installed: the class brings none. A character no installed font
  has is shown as a visible mark †, never as a wrong glyph.
- Links inside the document, with the mouse or the keyboard (Tab, Return), and
  back with Backspace †.
- Selection with the mouse; with the keyboard and select all †. Copy to the
  clipboard as IFF FTXT with the original UTF-8 (`native` copies a selection in
  ISO-8859-1); copy a code block with its button †.
- Scrolling, resizing, raw and IFF saving.

Not there yet, and planned ([roadmap](docs/native-next.md#functional-work)):
links to other documents and to web addresses, pictures (their alternative text
is shown), search, footnotes, links in the `native` profile. Remote pictures
will never be fetched by the class.

The [functional status](docs/native-next.md#functional-status-audit-of-2026-12-19)
lists every feature by profile, with its evidence and limits.

## Profiles

One source; the profile is chosen when the class is built.

| Profile | What it shows | Size, x86-64 |
|---|---|---:|
| `native` | text drawn by `text.datatype`: ISO-8859-1, one font | 165 KB |
| `cairo` | the rich view, left-to-right scripts | 3.5 MB |
| `bidi` (default) | the rich view, both directions | 3.6 MB |

The rich profiles fall back to text when they cannot draw: a screen of fewer
than 15 bits, no TrueType fonts, or not enough memory.
[Details](docs/build-profiles.md).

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
