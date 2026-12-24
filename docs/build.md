# Building the class

| You want to | You need | Start with |
|---|---|---|
| Build and test the portable core | Linux, a C compiler, Python 3, `patch` | `make test` |
| Build `markdown.datatype` | the above and your own AROS build, for any Linux host | `make setup AROS_BUILD=dir`, `make datatype` |
| Build it as part of AROS | an AROS source tree and its build | [In an AROS source tree](#in-an-aros-source-tree) |

`make help` lists the commands and `make doctor` says what is missing on your
machine. Everything is downloaded, checked by its sum and built below `build/`,
which Git ignores.

## With your own AROS

```sh
git clone https://github.com/JJDSNT/aros-markdown_datatype
cd aros-markdown_datatype
make setup AROS_BUILD=/path/to/aros-build     # once
make datatype PROFILE=native                  # or cairo, or bidi
make install PROFILE=native DEST=/path/to/AROS
```

`AROS_BUILD` is the directory where you ran AROS's `configure`, after a complete
`make`. Its compiler, headers and host tools are found from there and are only
read. If yours are arranged in another way, name them:

```sh
make setup AROS_CC=/path/to/x86_64-aros-gcc AROS_SDK=/path/to/AROS/Developer \
    AROS_TOOLS=/path/to/tools     # with genmodule and createdtdesc
```

| Profile | Extra tools | Processors | First build |
|---|---|---|---|
| `native` | none | any; run on x86-64 and emulated m68k | seconds |
| `cairo`, `bidi` (default) | the C++ compiler of AROS, `ninja`, `pkg-config`, `curl` | x86-64 and m68k | about 5 minutes, for Cairo, Pixman and HarfBuzz; later seconds |

What each one shows is in [build-profiles.md](build-profiles.md). The result is
in `build/datatype/<processor>-<profile>`, arranged as in `SYS:`, with the
licences to pass on with it:

```text
Classes/DataTypes/markdown.datatype
Devs/DataTypes/Markdown
Licenses/
```

`make install` copies the first two into `DEST`, the directory that is `SYS:` of
your AROS. In a running system, `AddDataTypes REFRESH` or a reboot does the rest.
Another `make setup` removes what was built for the AROS before.

## In an AROS source tree

`mmakefile.src` builds the `native` profile with AROS's own build system, in the
way contrib software is built:

```sh
cd /path/to/AROS                              # the source tree
mkdir -p contrib/datatypes
git clone https://github.com/JJDSNT/aros-markdown_datatype contrib/datatypes/markdown

cd /path/to/aros-build
make contrib-datatypes-markdown               # the class and its descriptor
```

MD4C is fetched into AROS's ports directory. Built for hosted x86-64 and for
amiga-m68k at AROS `d02e9b6ff6` or somewhat later. The rich profiles are not built
this way: they need static libraries with options of their own, so use
`make datatype` with the same AROS build.

This recipe is not part of AROS or contrib, and nothing was sent there.

## For work on the class

`native/Makefile` does the work of `make datatype` and takes `PAIR`, `AROS_TOOLS`,
`PROFILE` and `BUILD` directly. The tests inside AROS (`tests/qualify.sh`,
`tests/aros/`) use the qualified toolchains of
[aros-sdk](https://github.com/JJDSNT/aros-sdk) in `~/aros-sdk`, and the host tools
chosen by `make setup`.
