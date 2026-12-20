# Third-party notices

The code written for this project is under the [MIT licence](LICENSE). The
repository holds no code of others except the patches named below. The other
components are fetched or taken from AROS when building, and are **linked
statically into `markdown.datatype`**: whoever distributes the module
distributes them too, under their own licences. Full texts are in
[`licenses/`](licenses).

## In the module

| Component | Version, source | Licence used here | Profiles |
|---|---|---|---|
| MD4C | 0.6.0, `7fc1815a5e`, [github.com/mity/md4c](https://github.com/mity/md4c); with `tools/md4c-0.6.0-tabs.diff`, taken from MD4C's own commit `2671f25` | MIT, [text](licenses/md4c.txt) | all |
| AROS C library (`stdc`, static part) | from the AROS SDK the module is built with | AROS Public License 1.1, [text](licenses/AROS-APL-1.1.txt); source at [github.com/aros-development-team/AROS](https://github.com/aros-development-team/AROS) | all |
| Cairo | 1.18.4, [cairographics.org/releases](https://www.cairographics.org/releases/cairo-1.18.4.tar.xz), SHA-256 `445ed820…2ccb`; **with the patch [`third_party/cairo-1.18.4-aros.diff`](third_party/cairo-1.18.4-aros.diff)** | **MPL 1.1**, chosen among the LGPL 2.1 and MPL 1.1 that Cairo offers; [terms](licenses/cairo.txt), [MPL](licenses/cairo-MPL-1.1.txt) | `cairo`, `bidi` |
| Pixman | 0.46.4, [cairographics.org/releases](https://www.cairographics.org/releases/pixman-0.46.4.tar.gz), SHA-256 `d09c44eb…591c`; `pixman-config.h` of AROS contrib, `gfx/libs/pixman/aros` | MIT, [text](licenses/pixman.txt) | `cairo`, `bidi` |
| HarfBuzz | 14.5.0, [github.com/harfbuzz/harfbuzz](https://github.com/harfbuzz/harfbuzz/releases/download/14.5.0/harfbuzz-14.5.0.tar.xz), SHA-256 `b7132e14…92b9` | "Old MIT", and MIT for its Universal Shaping Engine data, [text](licenses/harfbuzz.txt) | `cairo`, `bidi` |
| FreeType | 2.15.0 with the AROS patch `workbench/libs/freetype2/freetype-2.15.0-aros.diff`, from the AROS SDK | **FTL**, chosen among the FTL and GPLv2 that FreeType offers, [text](licenses/freetype-FTL.txt) | `cairo`, `bidi` |
| libpng | 1.6.59, from the AROS SDK, unchanged | PNG Reference Library License v2, [text](licenses/libpng.txt) | `cairo`, `bidi` |
| zlib | 1.3.1, from the AROS SDK | zlib, [text](licenses/zlib.txt) | `cairo`, `bidi` |
| libunibreak | 8.0.1, `ff24f284a5`, [github.com/adah1972/libunibreak](https://github.com/adah1972/libunibreak) | zlib, [text](licenses/libunibreak.txt) | `cairo`, `bidi` |
| SheenBidi | 3.0.0, `cfe430e737`, [github.com/Tehreer/SheenBidi](https://github.com/Tehreer/SheenBidi) | Apache 2.0, [text](licenses/sheenbidi-Apache-2.0.txt); it has no NOTICE file | `bidi` |
| GCC runtime | `libgcc`, from the toolchain | GPL 3 with the GCC Runtime Library Exception: no notice is required | `cairo`, `bidi` |

### Unicode data

MD4C, HarfBuzz, libunibreak and SheenBidi contain tables made from the Unicode
Character Database. The tests download Unicode test files when run; they are not
kept here and not distributed.

> Copyright © 1991-2026 Unicode, Inc. Distributed under the
> [Unicode License V3](licenses/unicode.txt).

### FreeType

> Portions of this software are copyright © 2006-2026 The FreeType Project
> (https://freetype.org). All rights reserved.

## When distributing the module

- Ship `LICENSE`, this file and `licenses/` with it.
- **Cairo, MPL 1.1, sections 3.2 and 3.6:** the source of the Cairo that is
  inside must be available, and the distributor answers for it even when a third
  party hosts it. Each release that carries a rich module therefore carries, as
  well, `cairo-1.18.4.tar.xz` and `third_party/cairo-1.18.4-aros.diff`, or names
  the place where both stay available for at least twelve months. The patch is
  kept here for that reason. It is the one of AROS contrib, commit `4c8961010`,
  `development/libs/cairo/`. It changes the build files and two private headers,
  so Cairo runs without threads.
- **FreeType, FTL:** the documentation of the distribution keeps the credit
  above.
- **SheenBidi, Apache 2.0:** a copy of the licence goes with it.
- **MD4C, HarfBuzz, Pixman, libunibreak, libpng, zlib:** their notices go with it,
  in `licenses/`. None of them asks for its source to be offered.
- The module contains no fonts. Fonts are the system's matter.

## Only for building or testing, not distributed

Meson 1.12.1 (Apache 2.0) builds HarfBuzz and Cairo. The CommonMark and GFM
specifications and the Unicode test files are downloaded by the tests. None of
them is kept here or ends up in the module.
