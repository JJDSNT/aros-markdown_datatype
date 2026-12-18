# AROS Markdown DataType

Research and development of a native, read-only `markdown.datatype` for AROS. Its purpose is to make Markdown documents available to MultiView and other DataTypes clients through `datatypes.library`, without a browser, temporary HTML files, or an external viewer.

This is an independent contribution to the native AROS document infrastructure.

## Status

Research phase — **no AROS binary or installed DataType exists in this repository yet.**

The first source audit identified the existing AROS HTML and AmigaGuide DataTypes, fixed-font restrictions in the text superclass, and UTF-8 detection and rendering constraints. A native-host smoke probe of MD4C v0.6.0 has validated the event-oriented parser approach, but AROS runtime qualification is still pending.

- [Research report and initial roadmap](docs/research/0001-native-markdown-datatype.md)
- [Reproducible MD4C callback probe](research/probes/md4c_callbacks.c)

## Proposed direction

- Native BOOPSI DataType and installable file descriptor.
- Use a pinned portable C parser (MD4C is the leading candidate).
- Separate the input, semantic document model, layout, rendering and DataType integration.
- Target CommonMark 0.31.2, then explicitly selected GFM extensions; distinguish parsing correctness from visual support.
- Preserve UTF-8 source, with a defined rendering fallback where the native graphics stack cannot display a glyph.
- Support little- and big-endian targets, initially AROS hosted x86-64 and m68k.
- Prefer reuse of AROS infrastructure and avoid new external dependencies where possible.

Architecture and license choices remain provisional until the first native qualification gates. No other AROS project is a prerequisite.
