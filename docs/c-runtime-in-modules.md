# The C library in a module shared by programs

Date: 2026-12-19. Compares what `markdown.datatype` and `inference.library`
(its ISSUE-0029) met, so that the two projects do not solve one problem twice.
AROS sources are those of commit `37ec9a91d0`.

## The limitation

A library or class is loaded by one program, used by many and expunged by any.
The C library of AROS is in three libraries with different contracts:

| Library | Base | For a shared module |
|---|---|---|
| `stdc.library` | one for each opener | suits, except allocation: its `malloc()` pool belongs to the program that opened it |
| `stdcio.library` | one for each opener | not used here; its streams belong to the opener |
| `posixc.library` | one for each task | does not suit |
| `png`, `z1`, `bz2`, `lzma`, `zstd`, `jfif`, `tiff`, `usergroup` | one for each task | do not suit when opened by the module itself |

Linked in the usual way, a module opens them while it is initialised, on the
task of the program that happened to load it (on all but m68k), and closes them
when it is expunged. The base it holds is then that program's, not its own.

## Two failures, one cause

| | `inference.library` | `markdown.datatype` |
|---|---|---|
| When | the module stays; the next command of the same Shell runs | the module is expunged by another program than the one that loaded it |
| What happens | the new program is given the base of the ended one | the expunging program loses its own base |
| Seen as | lost output, hang, trap in `__strtoll_StdCBase_relwrapper` | trap in `____vcformat_StdCBase_relwrapper`, `__init_fd` |
| Evidence | probes with marked bases, source | the failing sequence, its disappearance without the library, source |

The common cause, that a module holds a base which belongs to a program, is
established from the source for both. That the second failure takes exactly the
path through `CloseLib` described here is inferred; no base was traced.

## Two answers, for two needs

`inference.library` needs a C library: files, streams, threads, and memory
that outlives its clients. It opens `posixc.library` on a process of its own
that lives as long as the library (`src/runtime/crt.c` on its branch
`issue-0029-crt-context`).

`markdown.datatype` needs none of it. Fonts are in memory, and there are no
files, streams or PNG. Not linking the library is the design, not a way around
it: a process and an open runtime for functions that are never useful would be
waste. `native/libc.c` satisfies the references, `native/memory.c` allocates.

Of the functions of `posixc.library`, 72 are linked into `inference.library`
and 28 were referred to here; 16 are common, all of them streams, time and
environment. They have no common implementation to share: one project needs them
to work, the other needs them to do nothing.

## Why each dependency was dropped

| Dependency | Who refers to it | Reason |
|---|---|---|
| `posixc.library` | Cairo, HarfBuzz, FreeType: files, messages, `getenv()`, locale | contract above; also makes DOS calls, which input.device cannot |
| `stdcio.library` | only through posixc | goes with it |
| `png.library` | Cairo's PNG functions, FreeType's PNG glyphs | per task; not used. A font with PNG glyphs is not shown |
| `z.library` | FreeType's compressed fonts | the same |
| libstdc++ | HarfBuzz: `std::__throw_system_error()` of `std::mutex` | brings in exception handling, which keeps 72704 bytes after expunge. HarfBuzz is built without exceptions |
| `strdup()`, `strndup()` of stdc | Cairo | allocate from the opener's pool, and the module frees with its own `free()` |

`tests/aros/module_libraries.py` follows the libraries that a module can open,
through the system image, and fails on one with a base for each task. It stops
at libraries that are open before any class is loaded. `native/Makefile` refuses
the direct ones at link time.

## Candidates for a solution in AROS

None is decided, written or proposed to AROS.

1. **Tell the author.** genmodule, or the link step, can warn when a module
   other than a program opens a `pertaskbase` library in its root base. The
   source already explains the hazard beside `norootrellibs`; the SDK
   documentation does not say that usual linking is unsafe for a shared module.
   Smallest step, useful to both projects.
2. **A C runtime for modules.** What `crt.c` does, offered by the startup code
   as an option of genmodule: a context owned by the module. Serves modules
   that need a C library. Would replace inference's own version.
3. **Close only what is one's own.** `CloseLib` of a `pertaskbase` library could
   leave the slot of a task alone that did not open the base. Might cure the
   failure seen here, not the one of inference.
4. **Program identity.** `RunCommand()` keeps task storage between commands.
   Concerns only the failure of inference; see
   `~/aros-sdk/notes/2026-12-13-pertaskbase-reuse-across-commands.md`.

Before any of them: a small module and two programs that show both failures
without either project.
