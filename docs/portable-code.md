# Fenced and indented code — portable checkpoint

Date: 2026-12-18. Builds on the [semantic core](portable-core.md),
[layout](portable-layout.md) and [Cairo renderer](portable-rendering.md).
This advances the portable R2/R5 portions; it is not native acceptance.

## Syntax and semantics

- The pinned MD4C parser recognizes both backtick and tilde fences in
  CommonMark and GFM. An opening fence has at least three identical
  characters; a closing fence must use the same character and at least
  the opening length. Shorter and mixed fences inside code are literal.
- Opening indentation, a closing fence of greater length, the optional
  information string/language, end-of-file without a closing fence, and
  indented code are exercised. ASCII apostrophes and typographic quotes
  are not code fences. Code contents are literal, not recursively parsed
  as Markdown or executed. The original source buffer remains unchanged;
  MD4C 0.6.0 reports indentation as spaces, and the core puts back the
  original tabs, except one of which a list or quote took a part. Lines made
  only of blanks keep the spaces until MD4C's own correction is used.
- The language identifier is retained. The subsequent
  [interaction checkpoint](portable-interaction.md) adds lexical highlighting
  for recognized languages and plain-text code copying. These tests do not
  constitute full CommonMark/GFM conformance.

## Layout and rendering policy

Literal code lines preserve their line structure rather than wrapping at
the viewport width. The document width expands as necessary and the
existing horizontal viewport scroll exposes the overflow. The Cairo
background extends to the actual code-line width.

A literal tab becomes a blank fragment with its semantic byte offset,
one-byte length and measured advance. The next tab stop is computed
relative to the start of the literal line, using four measured spaces by
default. The portable options allow 1–64 columns, subject to checked
geometry; the Cairo profile uses the default. Inline code uses a fixed
tab advance of four measured spaces by default rather than depending on
the final position of a pending wrapped word. Literal tabs do not reach
HarfBuzz; the renderer measures a space and paints no glyph for the tab.
Raw HTML remains inert with the existing wrapping policy.

The conservative LTR shaping restrictions, missing-glyph rejection,
64 KiB per measured span and existing geometry/resource limits still
apply. Full Unicode shaping and native AROS rendering remain pending.

## Evidence

- Linux x86-64: `make test test-hb test-cairo render-demo` passed 19
  semantic, 18 layout, 6 real-font and 8 Cairo test groups (51 total).
  This includes the previous allocation-injection checks.
- Both fence spellings rendered identical pixels over the same 530x87
  viewport. Two tab fragments were verified. The long-code horizontal
  crop matched 8,698 of 8,700 pixels exactly, with maximum channel
  difference 4; the test allows a bounded rasterization tolerance
  (at most 1% differing pixels, maximum channel delta 16).
  The existing 15,000-pixel and 18,480-pixel scroll comparisons remain
  exact.
- Local ASan/UBSan passed the four test targets and demo; LeakSanitizer
  was disabled locally due to the recorded host restriction. CI retains
  leak detection.
- The expanded [fixture](../tests/fixtures/render.md) produces a 620x1001
  PNG, 36 lines and 250 measured spans. Local SHA-256:
  `b8cdbf619c8b94fb7864625484477e4d22f4c55b59da8698664aad8e76b1d8b6`.
  The CI render artifact is generated rather than checked into Git.

No changes to upstream MD4C, Cairo or Pixman were required by this
checkpoint. Native AROS x86-64 and big-endian m68k, the native class and
bitmap bridge, and the Cairo mutex/Pixman task-local-storage gates remain
open.

The [navigation checkpoint](portable-navigation.md) adds the rendered
code header and copy control, using the semantic code-byte exporter.
