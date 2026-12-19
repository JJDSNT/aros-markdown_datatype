# Architecture decision: one rich renderer

> **C5 is reopened (2026-12-19).** The owner suspended the removal of the
> alternatives until the three paths are compared under equal conditions. The
> comparison is [done](renderer-comparison.md#equal-conditions) and recommends
> this same architecture; the decision is the owner's and is pending. The goal
> of one rich architecture never changed.

Date: 2026-12-19. Status: accepted by the project owner. This settles the open
decision 2 of [research 0001](research/0001-native-markdown-datatype.md#8-open-decisions)
and closes gate C5 of [research 0002](research/0002-cairo-charset-unicode.md#7-recommendation-and-decision-gates).

```text
markdown.datatype
 |- Markdown parser and semantic model          amdt.c, MD4C
 |- unified page compositor with bidi           amdt_cairo_bidi_page.c
 |- geometry, layout, Unicode and interaction   amdt_bidi_*, amdt_display*, amdt_layout.c, amdt_viewer.c
 |- Cairo, Pixman, HarfBuzz, FreeType
 `- text.datatype                               superclass contract, printing, contingency
```

One DataType, one rich page compositor, one preferred rendering path. The
alternatives existed to get around possible blockers on the preferred path,
not to become options in the product. Nothing selects a renderer: the text
lines of `text.datatype` serve the superclass contract, printing and failures
(no usable font, no memory, unsuitable screen) and are not a second renderer
offered to the user.

## The preferred path and why it stands

Research 0001 proposed to prove a `text.datatype` subclass first and to move to
a class with its own layout if that was not enough. Research 0002, section 7,
then made Cairo the primary rich renderer, because the text renderer has one
font and rows of one height. Research 0002 also considered a simpler native
backend for small machines; that is withdrawn. Such machines get the same
compositor within their memory, or the contingency.

## C5 closed

C5 asked for a comparison of size, speed, memory and quality between a text
backend and Cairo. It is closed without that comparison: its purpose was to
choose, and the evidence already decides.

| Evidence | Result |
|---|---|
| Text path in MultiView | works; cannot show heading sizes, tables with cell boxes, syntax colours or right-to-left text |
| Pixman, Cairo, HarfBuzz, FreeType on hosted x86-64 AROS | built; all test groups pass; 11 reference pictures identical to the host |
| Transfer to a window | 24-bit hosted screen, exact pixels, clipping respected |
| Original against bidi compositor, 1354 CommonMark and GFM examples | same acceptance on every one |
| Right-to-left text, keyboard caret, cancellable layout | bidi compositor only |

The measured comparison is in [renderer-comparison.md](renderer-comparison.md); the
port numbers are in [native-next.md](native-next.md#graphics-ports-on-hosted-aros-2026-12-19).

## Convergence

1. Done: the [bidi compositor](bidi-compositor.md) has no fixed ceiling on
   document size, shows a substitute for what no font can draw, and has the
   compact spacing.
2. Done on hosted x86-64: it is [in the class](native-class.md).
3. Suspended until the owner decides on C5: retire the original page compositor (`amdt_cairo_page_build` for whole
   documents, its ink index and the `UNICODE_BREAKS` variant), in a commit of
   its own, only when every function and regression test it has is shown to be
   covered. Until then it stays, as the reference; afterwards it remains in the
   git history. `amdt_layout.c` and the literal part of `amdt_cairo.c` stay:
   the compositor uses them for code and HTML blocks.

When the removal resumes: shared components stay; its coverage is shown to be
equalled or exceeded; relevant tests are migrated, not deleted; conditional
paths, build options and structures that only it used go; the smaller binary
and complexity are verified; the whole qualification is repeated. The result is
one rich compositor, not two behind a common interface.

## Open, and not presumed

- m68k compatibility is an architectural goal. A limitation there has to come
  from a test, not from an expectation.
- The possible FreeType failure without memory blocks *production*
  qualification, not integration; see
  [aros-bugs-and-limitations.md](aros-bugs-and-limitations.md).
- Cairo mutexes and Pixman thread-local storage (C1a to C1c) stay open;
  rendering is serialized until they are qualified.
