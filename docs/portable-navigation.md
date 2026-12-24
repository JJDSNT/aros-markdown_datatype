# Portable navigation and code-block controls

Date: 2026-12-18. Advances portable R2/R3/R5 on top of
[selection and syntax coloring](portable-interaction.md) and
[semantic conformance](portable-conformance.md).

## Code controls and hit testing

The Cairo profile reserves a 28 px header and a 34 px action area for each
code block, with a two-overlapping-pages copy icon at the right. Simple
language identifiers are displayed when space permits. Empty code blocks
also have a header. The portable layout options keep these dimensions
zero by default; consumers opt in explicitly. Generated header decorations
are not text and never enter semantic selection or copy. Long code and its
header share document geometry and horizontal scroll; a native menu or
keyboard command should keep code copy reachable if its button is offscreen.

`amdt_action_at` and `amdt_cairo_action_at` use exact hit rectangles
for link fragments (including wrapped labels and table cells) and copy
buttons. Unlike caret snapping, neither a margin nor an adjacent gap
activates a link. The Cairo adapter applies viewport clipping and both
scroll offsets. `amdt_action_for_node` permits a keyboard/menu consumer
to invoke the same intent by semantic node ID. `amdt_action_click` accepts
a matching press and release only if no intervening drag or cancellation
was reported. The [portable viewer](portable-viewer.md) now manages the gesture threshold,
selection, viewport, intra-document history and cancellation on reflow.
Native consumers must still bind focus, pointer capture, input events
and lifecycle cancellation.
All action IDs are bound to the immutable document; its lifetime must
outlast the action.

`amdt_action_copy_code` uses the existing two-pass UTF-8 exporter:
exact semantic code bytes, no fence or language header. It does not write
the OS clipboard; the native consumer must do so and acknowledge success
only after the write succeeds.

## Link routing

`amdt_action_navigation` classifies a semantic link target without I/O.
It never interprets a string as a command, executes code, opens a browser,
reads a file, or modifies the document.

| Route | Handling |
| --- | --- |
| `#` | Document top. |
| `#heading-slug` | Search parsed heading nodes; percent-decode a bounded UTF-8 anchor. Resolve its current layout Y via `amdt_action_anchor_y` or `amdt_cairo_anchor_scroll`; clamp scrolling in the caller. |
| Unknown anchor | Explicit missing-anchor result. |
| HTTP, HTTPS, mailto | External candidate only. Require native validation and authorization before handing off. |
| Relative references | Candidate only: resolve against the actual document base with DOS path/lock semantics and the consumer's trust policy. |
| Unsafe/unknown schemes and malformed targets | Blocked by the portable preliminary policy. |

Heading slugs lower ASCII, collapse whitespace into hyphens, remove ASCII
punctuation except hyphen and underscore, and preserve UTF-8 bytes. First
duplicate matches. This is not a promise of exact GitHub anchor semantics,
full Unicode case folding or HTML anchors; raw HTML remains inert.

The preliminary policy rejects raw control characters, spaces, backslash,
quotes, angle brackets, backticks, malformed percent escapes and dangerous
encoded delimiters/control characters. HTTP(S) needs an authority and rejects
userinfo and escaped authority; absolute and scheme-relative paths are blocked,
as are unknown schemes including `file:`, `javascript:` and AROS device
assigns. Classification is deliberately not a complete URI parser/security
boundary; in particular it is not permission to access the network or a file.

## Native integration gates (open)

External links are done since 2026-12-24: [how](native-class.md#links-to-the-web-and-to-mail).

- Bind actual DataTypes/MultiView input, selection vs click, focus and
  keyboard/menu navigation; show destination feedback, hover/focus state,
  a missing-anchor error, and copy-success/failure feedback.
- Connect the clipboard device with a tested interoperable UTF-8 contract.
- For external links, evaluate the optional
  [OpenURL.library upstream](https://github.com/jens-maus/libopenurl),
  whose public header `include/clib/openurl_protos.h` declares URL_OpenA
  and URL_Open. It advertises AROS support, but availability in the target
  distribution, binary/linkage compatibility, opener configuration and
  safe handling of URI parameters are not yet qualified. Probe availability
  at runtime, handle absence/failure, and let the native consumer authorize
  and perform dispatch after an explicit click. Do not spawn a shell,
  interpolate the URI into commands or ARexx templates, auto-open links on
  load, or make OpenURL mandatory for rendering.
- Resolve a relative reference against a trusted current document, validate
  the resolved target with the native consumer and open only as authorized.
  Define document replacement and cross-document history, non-Markdown
  targets and paths outside the trusted directory separately. Same-document
  history and back/forward are now portable.
- Qualify multiple instances, actual device clipboard and hyperlink opening,
  scroll/resize, cancellations, ownership, x86-64 and big-endian m68k.
  The native renderer/BOOPSI and Cairo mutex/Pixman TLS gates remain open.

## Evidence

Linux x86-64 host: 20 model, 19 layout, 8 interaction, 6 shaping and
12 Cairo groups (65 total), plus the unchanged pinned 703-case corpus
(691 matched, 1 crash-only passed, 11 documented differences, no regressions).
The normal and ASan/UBSan builds pass; leak checking is disabled locally
due to the recorded host restriction and remains on in CI.

Tests exercised two rendered code buttons (including an empty block),
actual icon outline pixels, exact UTF-8 extraction, click/drag cancellation,
viewport and scroll boundaries, eight link fragments including table links,
24 target policy cases, Portuguese percent-encoded anchors and first
duplicate resolution. An anchor moved from Y=150 px to Y=336 px on reflow;
the rendered crop matched. Both fence spellings render equivalently.

The demo is 620x1293, 47 lines and 278 shaped spans. Normal and sanitized
PNG SHA-256 match:
`16a40d712b93f0b7bdb889da9d179e7716b6254a54f6b527079cf174e5f9b9b8`.
No native AROS binary, real clipboard write or external opener execution was
produced. No native gate has been accepted; no upstream ports were modified.
See [remaining work](native-next.md) for the consolidated native checklist
and [portable viewer](portable-viewer.md) for subsequent test evidence.
