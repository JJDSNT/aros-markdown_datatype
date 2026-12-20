# Upstream contributions: inventory and roadmap

Date: 2026-12-19. Every opportunity found while developing this DataType, with
where it belongs, and an order to work on them. **Nothing here was sent, and
nothing is sent without the owner's authorization.** How this project lives with
each problem meanwhile is in
[aros-bugs-and-limitations.md](aros-bugs-and-limitations.md).

## How to read it

- **State:** *shown* = reproduced by us or in the issue cited; *read* = follows
  from the source, not reproduced; *open* = cause not known.
- **Effort:** S = one place and one test; M = several places, or a test that
  needs building first; L = a design to be agreed with the maintainers.
- **Priority:** P0 blocks (security, memory corruption, crash, production); P1
  quick win, small, independent, low risk, easy to prove; P2 structural; P3
  strategic.
- Searched for duplicates in the issues and pull requests of AROS, contrib and
  HarfBuzz on 2026-12-19, by key words; none found unless one is cited. Search
  again before proposing.

## Versions

AROS `master` was `75ad41e574`; tests use `37ec9a91d0`.

| Component | Repository | Used here | Latest | After our change |
|---|---|---|---|---|
| datatypes.library | AROS `workbench/libs/datatypes` | 45.4 | 45.4 | 45.5 for the group D |
| text.datatype | AROS `workbench/classes/datatypes/text` | 50.2 | 50.2 | 50.3 |
| freetype2.library | AROS `workbench/libs/freetype2` | FreeType 2.15.0 | 7.1, FreeType 2.15.0 | 7.2 |
| posixc.library, stdc.library | AROS `compiler/crt` | as in the pair | 0.52, 0.55 | depends on the design |
| genmodule | AROS `tools/genmodule` | as in the pair | no version of its own | none |
| Cairo | contrib `development/libs/cairo` | 1.18.4 | 1.18.6 (2026-09-20); contrib has 1.18.4 | recipe only |
| Pixman | contrib `gfx/libs/pixman` | 0.46.4 | 0.46.4 (2025-07-20) | recipe only |
| HarfBuzz | contrib `development/libs/harfbuzz` | 14.5.0 | 15.2.0 (2026-11-19); contrib has 14.5.0 | recipe only |
| SheenBidi | not in contrib | 3.0.0 with the fix of its #61 | 3.1.0 (2026-12-06) | none |
| libunibreak | not in contrib | 8.0.1 | 8.0.1 | none |

Three numbers must not be confused: the version of the *original library* (FreeType
2.15.0), the state of its *AROS port* (our change to `freetype-2.15.0-aros.diff`,
with no number of its own), and the version of the *AROS library* (freetype2.library
7.1, to become 7.2). A correction of a port changes the second and third, never
the first.

AROS modules gain one minor version when their behaviour changes; whether a fix
alone does is for the maintainer to say. Recipes keep the version of the
library; changes in a library itself follow that project.

## Inventory

### D. DataTypes and Intuition (AROS core)

| Id | What | State and evidence | Solution | Effort, risk | Priority |
|---|---|---|---|---|---|
| D1 | `PrintDTObjectA()` crashes the caller: `printdtobjecta.c:208` passes the library base as first argument of `setattrs()`. Affects 45.4 and `master` | shown: every call crashes. Corrected in a local branch, with two faults beside it (read): the object stayed marked as printing if no process could be made; `DTA_PrinterProc` was set after the process could have ended | drop the argument | S, very low | P1, first: it is a crash, but no known program calls it |
| D2 | `NewDTObjectA()` returns no reason when the class refuses: `SetIoErr(error)` with 0 (`newdtobjecta.c:358`) | shown, also when `ObtainDataTypeA()` finds no type. Corrected in a local branch | keep the code the class left | S, low: check callers that test for 0 | P1 |
| D3 | `ObtainDataTypeA()` uses the head of an empty list (`obtaindatatypea.c:196`) | **shown**: crash when `AddDataTypes` has not run. Corrected in a local branch. Asked for in the review of PR [2770](https://github.com/aros-development-team/AROS/pull/2770) | test for NULL | S, very low | P1; coordinate with the author of 2770 |
| D4 | A 0-byte file has no type (`helpfuncs.c:259`) | shown. Perhaps intended | ask first; then match by name | S, medium: other types change | P2 |
| D5 | `CopyText()`, `PrintText()` read the line list without `si_Lock` (`textclass.c`) | read | a shared lock for readers | M, medium: deadlock with slow printers | P2 |
| D6 | Search announced but compiled out (`textclass.c:3097`, no `DTM_TRIGGER`) | read. Affects every text type | enable and test, or stop announcing it | M, low | P2; not announcing it is S |
| D7 | Outline fonts lose the bottom of g, p, j | shown, cause open: also plain text in `ascii.datatype` | find whether the height comes from diskfont or from the class | M | P2 |
| D8 | One font, one row height, 8-bit text, 16-bit positions in `struct Line` | by design | none proposed: our view does not need it | L | none |
| D9 | Layout of `text.datatype` classes taking 1.2 s | closed: [the cause was in this project](renderer-comparison.md#the-12-seconds-explained) and is corrected | none | none | none |
| D10 | A window resized by a program waits up to 100 ms: `DoASyncAction()` (`rom/intuition/inputhandler_actions.c`) queues the action and does not wake input.device, which looks at the queue with its next event, at worst its timer | delay shown (a layout of 1 ms, a cycle of 100 ms); cause read | wake input.device when the queue was empty. First ask whether the delay is meant to merge requests | S, medium: order of events | P2 |
| D11 | `Text()` takes 155 to 550 us a call with an outline font on the hosted system, also for 5 characters, against 5 us of `RectFill()`. Every scroll of a text DataType pays it for each run | shown with `drawing.c`; cause open, and may be of the hosted display only | trace first, on a native system too | M | P2 |
| D12 | MultiView answers "Sorry, not supported yet" to Edit/Select All (`main.c`, `MSG_MEN_EDIT_SELECTALL`), though it looks for `DTM_SELECT` in the class | shown. No class can offer it through MultiView | send `DTM_SELECT` to a class that has it, else disable the item | S, low: the meaning of the method's rectangle for "all" has to be agreed, and `text.datatype` announces it without doing it | P2 |
| D13 | `text.datatype` copies and saves the lines of the display, in 8 bits, without saying in which character set; its selection cannot be read by a subclass | shown: what ISO-8859-1 lacks becomes `?` in every subclass. [Details](aros-bugs-and-limitations.md#textdatatype-copies-and-saves-only-iso-8859-1-seen) | first agree on how FTXT names its character set: Zune's text classes look for `CSET`, MorphOS also has `UTF8`, and nothing in AROS writes either. Then a way for a subclass to give the text of a selection, or to read what is marked | M, medium: old programs read the first `CHRS` and must go on working | P2: our class does not wait for it |

### F. FreeType in AROS

| Id | What | State and evidence | Solution | Effort, risk | Priority |
|---|---|---|---|---|---|
| F1 | `ft_alloc()` writes through the result of `AllocPooled()` unchecked (`freetype-2.15.0-aros.diff:90`): a write to address 0 when memory is short. Check `ft_realloc()` too | **shown**: the second allocation refused crashes the program. Corrected in a local branch; `ft_realloc()` was right but for what it calls | return NULL, which FreeType handles | S, very low | **P0**: blocks production of every user of outline fonts |
| F2 | The same function returns memory aligned to 4 bytes on 64-bit systems | **shown**: every block is 4 bytes off. Corrected with F1 | header of the size of the greatest alignment | S, low | P1, with F1 |
| F5 | `ft_alloc()` cuts the size to 32 bits: on 64-bit systems a request of 4 GB or more gets a block of a few bytes | **shown**, found by the test of F1. Corrected with F1 | keep the size in `IPTR` | S, very low | P1, with F1 |
| F3 | The pool is not protected between tasks | read; fixed by PR [2811](https://github.com/aros-development-team/AROS/pull/2811), open, review required, `mergeable` | support that PR; **do not duplicate** | none | P0, not ours |
| F4 | The library keeps the `posixc` base of the program that loads it: lost output and memory corruption in later commands | shown in issue [2100](https://github.com/aros-development-team/AROS/issues/2100), and seen by us | see R1; a library with one base cannot take `norootrellibs` | L | P0 for AROS; not ours to decide |

### R. C runtime, genmodule and module life cycle

| Id | What | State and evidence | Solution | Effort, risk | Priority |
|---|---|---|---|---|---|
| R1 | A shared module holds a base that belongs to a program: `posixc`, `png`, `z1`, `bz2`, `lzma`, `zstd`, `jfif`, `tiff`, `usergroup` | shown twice: this class (crash at expunge by another program) and `aros-inference` ISSUE-0029; issues [1699](https://github.com/aros-development-team/AROS/issues/1699), 2100. Our exact path through `CloseLib` is inferred | a C runtime owned by the module, offered by genmodule; [candidates](c-runtime-in-modules.md#candidates-for-a-solution-in-aros) | L, high | P3, the most valuable for all projects |
| R2 | Minimal program for the expunge case of R1; 1699 has one for the residency case | to write | small library, two programs, for `developer/debug/test/library` | M, none | P1, first step of R1 |
| R3 | The SDK does not say that normal linking is unsafe in a shared module | shown by two projects | warning in genmodule or at link, and a paragraph of documentation | S to M, low: no change of behaviour | P1 |
| R4 | `zstd.library` case of R1 | fixed by PR [2383](https://github.com/aros-development-team/AROS/pull/2383), open | support it. The other per-task libraries may need the same option: check each | S | P1, not ours |
| R5 | `malloc()` of `stdc.library` takes from the pool of the opener, and the static C library has none | shown | part of R1 | L | P3 |
| R6 | With several processors a process cannot leave a module safely, as `Forbid()` holds one processor | read (`rom/exec/forbid.c`); nothing run on SMP | a notice of the end of a process that is given after it left the code of the module; see also PR 2684, merged | L, high | P3; blocks our SMP qualification |
| R7 | The layout process has 40960 bytes of stack (16384 on m68k), fixed in `doasynclayout.c:191` | shown: Cairo used 30368 of them | let a class ask for its size | M, low | P3; our own stack works and stays |

### C. Cairo, Pixman, HarfBuzz

| Id | What | State and evidence | Solution | Effort, risk | Priority |
|---|---|---|---|---|---|
| C1 | Pixman's destructor is off in the contrib configuration (`pixman-config.h`, `TOOLCHAIN_SUPPORTS_ATTRIBUTE_DESTRUCTOR`): about 10 KB lost whenever a module with it leaves | shown: our port sets it, and expunge leaves 0 bytes | one define | S, very low. Check that programs run destructors | P1 |
| C2 | HarfBuzz frees its tables only with `HB_USE_ATEXIT`, off on AROS | shown, as C1. 15.2.0 decides by system and does not list AROS (`src/hb.hh`) | set it in the recipe; later add AROS to the list of HarfBuzz | S, medium: in a module `atexit` must belong to the module | P1 |
| C3 | HarfBuzz uses `std::mutex`, which brings in the exception pool of libstdc++ (72704 bytes kept) | shown. 15.2.0 takes its own macros: `hb_mutex_impl_*` in `src/hb-mutex.hh` | define them with Exec semaphores. Also removes a C++ dependency | M, low | P2 |
| C4 | Contrib has Cairo 1.18.4; 1.18.6 (2026-09) fixes a crash in clipping and gaps between rectangles | read in its release notes. Compatible, same series. **No benefit seen here**: neither defect appears in our pictures or tests | update the recipe, if a user of Cairo on AROS has one of the two defects or the maintainers want it; compare the pictures | S, low | P2: not for being new |
| C5 | Contrib's HarfBuzz 14.5.0 against 15.2.0: crashes and hangs with malformed fonts, faster shaping, and C13, which this DataType meets | release notes read; C13 shown; 15.2.0 not built here yet | update the recipe, [as planned](#harfbuzz-c5-and-c13) | M: shaping changes are intended | P1, after F1 and the quick wins |
| C6 | Cairo is built without mutexes (`CAIRO_NO_MUTEX`) | read | mutexes by Exec semaphores, in Cairo's `cairo-mutex-impl-private.h` (our gate C1a) | M, medium | P2 |
| C7 | Pixman is built with `PIXMAN_NO_TLS` | read. Plan in [research 0003](research/0003-pixman-tls-concurrency.md) (C1b) | task storage, freed at the end of the task | L, high | P2, after C6; both are useful only together (C1c) |
| C8 | HarfBuzz goes on with an empty table when memory fails, and remembers it | shown: 22 of 684 failures gave a wrong picture without an error. Still so in 15.2.0 (`hb-machinery.hh`, `get_stored`) | a way to know that a face has failed; ask HarfBuzz first | M to L, medium | P2, in HarfBuzz itself |
| C9 | Cairo keeps up to 256 released fonts with their files | shown: 4.2 MB for each load of 7 fonts | by design; `cairo_debug_reset_static_data()` exists. Document it for AROS modules | S | P3 |
| C10 | `WritePixelArrayAlpha()` expects colours not multiplied by alpha | shown; a convention | a mode for premultiplied pixels in cybergraphics.library, if others want it | M, low | P3 |
| C11 | SheenBidi and libunibreak have no recipe in contrib | by us, built for AROS here | recipes, if another project wants them. Check first that 3.1.0 has the fix of #61 | S each | P3 |
| C12 | libunibreak 8.0.1 does not take a number at the very start of a text as one: `1/2` may break after the slash there and nowhere else | shown: our random comparison of 400,000 texts. Not checked against the text of UAX #14 | check the rule, then report with the example | S, low | P3, in libunibreak itself |
| C13 | HarfBuzz 14.5.0 gives a false lack of memory for a run of 524,289 to 1,048,575 characters with kerning: the limit of operations, 4096 for each character, does not fit the `int max_ops` (`hb-buffer.cc`, `enter()`) | shown with HarfBuzz alone: [harfbuzz_max_ops.c](../research/probes/harfbuzz_max_ops.c). Already corrected in 15.2.0 (read: `hb_clamp` of a 64-bit product) | **nothing to propose to HarfBuzz**; comes with C5 | none | with C5 |

### T. Development tools

| Id | What | State and evidence | Solution | Effort, risk | Priority |
|---|---|---|---|---|---|
| T1 | `emul-handler` opens read-write even to read; over an overlay file system the host then copies the file, and AROS timer signals interrupt the copy for ever | shown with a 19 MB font | open read-only when that is all that is asked; repeat what a signal interrupted | M, medium | P2 |
| T2 | The shell leaves `RC` unchanged when a program cannot be loaded | shown | set it to an error | S, medium: scripts may depend on it | P2 |
| T3 | The loader has no GOT relocations: code built position-independent is refused | shown with Cairo built as static PIC | say so in the error; or support them | S / L | P3 |
| T4 | The clock moves in steps of about 5 ms | shown; also AROS-CLOCK-1 of `aros-websockets` | belongs to that project's list | none | none |

## Quick wins

Small, independent and provable now, in this order: **F1 with F2**, **D1**,
**D2**, **D3**, **C1**, **C2**. C4 left the list: it is easy, but nobody is shown to need it. F1 is P0 and also the quickest of the list. R3 is
next: it changes no behaviour and would have saved two projects the diagnosis.

## Roadmap

| Step | Contents | Version | Depends on | Accepted when |
|---|---|---|---|---|
| 1 | F1, F2: allocation in `ftsystem.c` | freetype2 7.2 | merges with PR 2811, same file: base it on whichever comes first | every allocation of a font load and render fails in turn, no crash; addresses aligned; 11 pictures unchanged |
| 2 | D1, D2, D3, each its own commit in one pull request for datatypes.library | 45.5 | D3 agreed in PR 2770 | a test for each in `developer/debug/test`, failing before and passing after; MultiView opens, refuses and prints |
| 3 | C1, C2: release at expunge | recipes | none | load, use and expunge 6 times: 0 bytes lost; Pixman's tests as before |
| 4 | C5, and C4 if wanted: updates | HarfBuzz 15.2.0, Cairo 1.18.6 | step 3, not to mix causes | our corpora pass; picture differences are each explained |
| 5 | R2, R3: reproduction and warning | none | none | the program fails on `master`; the warning names module and library, and no module of AROS is blocked |
| 6 | R1 with R5: the design, as an issue before code | posixc, genmodule | step 5; issues 1699 and 2100 | both failures and ISSUE-0029 pass; inference can drop its own runtime |
| 7 | C3, C6, then C7 and C1c | recipes | step 4 | 8 processes without our semaphore for a long run, on SMP as well |
| 8 | D7, D6, D5, D10, D11, T1, T2 | text.datatype 50.3 and others | a decision of the maintainers on D6 | as stated for each |
| 9 | C8 in HarfBuzz, C12 in libunibreak | theirs | an answer from each project | no wrong picture without an error under refused allocations |

Steps 1 to 3 and 5 do not depend on each other. D5 and D6 share a version of
text.datatype, but not a pull request: one is about locking, one about a function.

### HarfBuzz (C5 and C13)

Unlike the update of Cairo (C4), this one has a benefit shown here. What to
check, on a branch of contrib, before proposing it:

| Subject | Accepted when |
|---|---|
| Port and recipe | builds for hosted x86-64 with the options of the recipe, C2 included; every change of the recipe has its reason written down |
| Other architectures | compiles for m68k and i386; what was not run is said to be not run |
| The defect | the program of C13 says 1 five times, on Linux and on AROS |
| Function | our corpora and renderer tests pass on both systems |
| Pictures | those that change are few, listed, and each is explained |
| Cost | size of the class, memory of an object, layout and resize times beside those of 14.5.0 |

### Evidence and state of the first items

| Item | How to reproduce | Test to bring | Issues and pull requests |
|---|---|---|---|
| F1, F2, F5 | `allocfail FONT` on the library of the image: crash, 256 of 256 blocks unaligned, a block for an impossible size | `developer/debug/test/freetype/allocfail.c`: each of 79 allocations refused in turn, 46 errors, no crash, no pool lost; the same test finds the pool `FT_New_Memory()` used to lose | [2811](https://github.com/aros-development-team/AROS/pull/2811) applies on top without a conflict |
| D1 | `dtapi PRINT`: crash | `developer/debug/test/datatypeslib/dtapi.c`: prints twice to a device that keeps the output | none |
| D2 | `dtapi REFUSE`, `dtapi TYPE`: `IoErr()` is 0 | the same: a class that refuses with a known code | none |
| D3 | `dtapi LIST` on a system started without `AddDataTypes`: crash | the same: 0 types | [2770](https://github.com/aros-development-team/AROS/pull/2770), open |
| C1, C2 | load, use and expunge a module six times, `AvailMem()` each time (`dtview flush`) | the same | none |
| R2 | to write, for the expunge case; issue 1699 has the residency case | the same | [1699](https://github.com/aros-development-team/AROS/issues/1699), [2100](https://github.com/aros-development-team/AROS/issues/2100), open |

Local branches of AROS, from `ac8f8469ba`, not sent anywhere. Built and tested
on hosted x86-64 only:

| Branch | Contents | Checked |
|---|---|---|
| `freetype2-alloc-failure` (`8d3f89e322`) | F1, F2, F5 in one commit with the test; freetype2 7.2 | old library fails, new one passes in three runs; text in an outline font has the same pixels; the changed file and the test compile for i386 |
| `datatypes-errors` (`8442d5443a`) | D1, D2, D3, a commit each, and the test; datatypes 45.5 | the same: old fails, new passes; MultiView draws the same; the test compiles for i386 |

Not done yet for either: a full build for i386 and m68k, and a run there. The
rich view has FreeType linked in from the SDK, so this project gains F1 only
when the SDK has it; our own test with refused memory has to include that pool then.

### Who else gains

| Step | Others |
|---|---|
| 1 | every program with outline fonts; the web browser that prompted PR 2811 |
| 2 | all DataTypes applications |
| 3, 4, 7 | every module or program on Cairo and HarfBuzz |
| 5, 6 | `aros-inference` (ISSUE-0029), `aros-agents`, `aros-websockets`, Mesa, freetype2.library |

### How each one is prepared

- A worktree and branch of its own for AROS or contrib, following
  `~/aros-sdk/WORKFLOW.md`, registered in `WORKSPACES.md`. Nothing of this
  repository goes with it.
- One subject for each pull request, with a test in the style of AROS that
  fails before and passes after. Built for x86-64 and i386; m68k where possible.
- Commits for AROS carry no signature of the assistant, as set by the owner in
  `aros-matter` (`AI_context/README.md`).
- When a step is merged and in the image used, its workaround here goes; see
  [the table](aros-bugs-and-limitations.md#workarounds-and-when-they-go).

### Kept elsewhere, not to be investigated twice

| Subject | Where |
|---|---|
| Bases reused between commands of a Shell | `~/aros-sdk/notes/2026-12-13-pertaskbase-reuse-across-commands.md`; `aros-inference` ISSUE-0029; AROS 1699, 2100 |
| mbedTLS, AROSTCP, clock, `time_t`, pthread headers | `aros-websockets` `docs/roadmap.md` |
| AROSTCP, mdnsd, Bonami | `aros-matter`, `aros-midihub` `docs/upstream-prs.md` |
| datatypes recognition tool | AROS PR 2770 |
