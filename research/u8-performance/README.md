# U8 against the commit before it

Date: 2026-12-20. Hosted x86-64, the reference image, profile `bidi`, window
560×380. Each version boots alone, five times, the two alternating
([run.sh](run.sh)); medians. "Before" is `96c265e`, the last commit without U8.
`latin.md` is `rich.md` without the characters Vera lacks. A first object is
the first of a font directory; "later" is the median of five more. Times of
opening leave out the 200 ms that the test waits for quiet.

| | Before | U8 | |
|---|---:|---:|---|
| Class opened | 90 ms | 80 ms | noise: one boot of each runs to 266 ms |
| First object of the class, Vera | 486 ms | 520 ms | noise: 440 to 575 ms in both |
| Later objects | 50 ms | 50 ms | the same, within one tick of the clock |
| **First object, fonts of the image, Latin text** | 75 ms, 1012 KB | **70 ms, 839 KB** | no catalogue; headings share the bold face |
| **First object, fonts of the image, Greek, Cyrillic, Hebrew** | 50 ms, 129 KB | **515 ms, 1056 KB** | catalogue of 86 files, Open Sans and Bellefair loaded |
| Next document with scripts no font has (Arabic, Han) | 55 ms, 152 KB | 55 ms, 2296 KB | catalogue not read again; more substitutes loaded for its other scripts |
| The same document again | 50 ms, 46 KB | 55 ms, 45 KB | nothing loaded again |
| Scroll step just after each first object, mean of 30 | 0.8-1.0 ms | 0.8-1.0 ms | the same as the 100 after it: no cost moved to the first scroll |
| Layout, `rich.md` / `big.md` | 99 / 99 ms | 104 / 99 ms | the same within noise |
| One scroll step drawn, both | 0.9 / 1.0 ms | 0.9 / 1.0 ms | the same |
| Memory of an object, `rich.md` / `big.md` | 129 / 3265 KB | 129 / 3269 KB | the same |

The clock of the hosted system moves in ticks of about 5 ms, so scroll steps
are timed in batches.

Before, the third line drew every non-Latin letter as a mark. The first try of
U8 read the catalogue for every first object, Latin text included: 555 ms
there. It is now read only when a document has characters the primary family
lacks, once for the life of the class.

**Where the 460 ms go** ([catalogue.c](catalogue.c), a guest just booted):

| 86 files | first pass | second pass |
|---|---:|---:|
| Listing the directory | 151 ms | |
| Opening and closing each file | 715 ms | 5 ms |
| Opening, reading and parsing (the catalogue) | 40 ms | 25 ms |

The time is the first touch of the directory and of each file after booting,
not the parsing (25 ms for all). Reading the small tables in one call instead
of five changed little. On other systems this depends on the file system.

**A catalogue that fails is read again.** Nothing is kept from a try that
failed for a passing reason (memory, a directory or file not there now); a
file that is no font, or a directory without fonts, is final. `dtview
catfaults`, run by `tests/aros/rich.sh`, refuses allocation n of the first
document with scripts, for each n, under a fresh assign each round: 86 faults,
86 next objects with every font (the same pixels), never more than one try per
object, 84 retries (two faults fell outside the catalogue), and after flushing
the module 0 blocks and 0 bytes left.

**Decided 2026-12-20: the catalogue stays in memory.** A catalogue kept between
boots (a file the class would write, keyed by name, size and date) would leave
only the listing; it is a possible later optimization, not on the roadmap.
