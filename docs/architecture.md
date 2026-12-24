# Architecture decision: one product, three build profiles

Date: 2026-12-19, as directed by the project owner. This settles the open
decision 2 of [research 0001](research/0001-native-markdown-datatype.md#8-open-decisions).

```text
markdown.datatype
 |- Markdown parser and semantic model          amdt.c, MD4C
 |- text rows                                   amdt_layout.c, amdt_textrows.c
 |- text.datatype                               superclass contract, printing, contingency
 |- native: view on graphics.library            amdt_plain.c, native/gfxview.c, on amdt_viewer.c
 |                                              ---- PROFILE=native ends here
 |- page compositor, geometry, interaction      amdt_cairo_bidi_page.c, amdt_bidi_*, amdt_display*, amdt_viewer_cairo.c
 |                                              controller: amdt_viewer.c, in the core, knows no graphics
 |- Cairo, Pixman, HarfBuzz, FreeType, libunibreak
 |                                              ---- PROFILE=cairo ends here
 `- SheenBidi                                   ---- PROFILE=bidi
```

One DataType, one public contract, one shared core. The [profiles](build-profiles.md)
exclude each other when building, and each contains only what it needs. They are
not products or options for the user. Within the rich profiles, text rows serve
the superclass contract, printing and failures (no usable font, no memory,
unsuitable screen).

There is **one** rich compositor. `cairo` and `bidi` are that compositor without
and with the bidirectional algorithm.

## Status of the decision

- Whether all three profiles stay is confirmed after qualification, m68k above
  all. The evidence so far is in [build-profiles.md](build-profiles.md#how-cairo-and-bidi-converged).
- Gate C5 of [research 0002](research/0002-cairo-charset-unicode.md#7-recommendation-and-decision-gates)
  asked for a comparison. It is delivered, as part of step A3:
  [renderer-comparison.md](renderer-comparison.md).
- The original page compositor (`amdt_cairo_page_build` for whole documents, its
  ink index and the `UNICODE_BREAKS` variant) is in no profile. It stays as the
  reference until the owner decides.

If it is removed one day: shared components stay (`amdt_layout.c` and the
literal part of `amdt_cairo.c` lay out code and HTML blocks); its coverage is
shown to be equalled; its tests are migrated, not deleted; options and
structures that only it used go; the smaller size and complexity are verified;
the whole qualification is repeated.

## Why Cairo for the rich view

Research 0001 proposed to prove a `text.datatype` subclass first. Research 0002,
section 7, then made Cairo the rich renderer, because the text renderer has one
font and rows of one height.

| Evidence | Result |
|---|---|
| Text path in MultiView | works; cannot show heading sizes, cell boxes, syntax colours or right-to-left text |
| Pixman, Cairo, HarfBuzz, FreeType on hosted x86-64 AROS | built; all test groups pass; pictures of 39 documents identical to the host |
| Transfer to a window | 24-bit hosted screen, exact pixels, clipping respected |
| Original against bidi compositor, 1354 CommonMark and GFM examples | same acceptance on every one |

## Open, and not presumed

- m68k is an architectural goal. A limitation there has to come from a test, not
  from an expectation.
- The possible FreeType failure without memory blocks *production*
  qualification; see [aros-bugs-and-limitations.md](aros-bugs-and-limitations.md).
- Cairo mutexes and Pixman thread-local storage (C1a to C1c) stay open;
  rendering is serialized until they are qualified.
