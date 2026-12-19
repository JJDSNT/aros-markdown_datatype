# Engineering guidelines

Date: 2026-12-19. Set by the project owner. They complement the
[architecture decision](architecture.md) and apply to all further work.

## 1. Library deficiencies are fixed in the library

The DataType carries no permanent complexity to compensate for a deficiency of
a library it uses. Each deficiency is investigated and, where technically
right, fixed at its origin, for every consumer of the library on AROS.

- A workaround is acceptable for investigation and qualification when it is
  documented, isolated and has an explicit criterion for its removal.
- Once the cause is fixed and qualified, the workaround goes. No redundant
  protection stays "just in case".
- Library work lives apart from the DataType: its own worktree, branch and
  commits. Nothing is sent upstream without the owner's authorization.

The list, with the removal criterion of each workaround, is in
[aros-bugs-and-limitations.md](aros-bugs-and-limitations.md#workarounds-and-when-they-go).

## 2. Optimized, for large and small machines

- No arbitrary fixed limit. Limits that come from structure (recursion depth,
  16-bit system structures) or from arithmetic safety stay.
- Memory grows with the real complexity of the document.
- Memory and work have operating budgets; running the system out of memory is
  not the normal way to find the limit.
- Avoidable quadratic costs are found and removed, and scaling is shown by
  measurement.
- No redundant allocation, copy, conversion, layout or drawing.
- Fonts, structures and caches are reused where the benefit is measured, with
  an explicit owner, life and size.
- Long operations can be cancelled, resizing and layout above all.
- Byte-order neutral, portable, and open to m68k.
- Every path releases what it took, partial failures included.
- No optimization or structure without a demonstrated need. A legitimate cost
  of Unicode coverage is accepted; an avoidable one is not.

Optimization never costs semantic correctness, visual quality, Unicode
conformance or maintainability.

## 3. Convergence

One rich page compositor, the bidi one, on Cairo. The alternatives were
instruments to reduce risk and do not stay in the product once the preferred
path is qualified. `text.datatype` serves the superclass contract, printing
and contingency, and is never a rendering option for the user.

## 4. Evidence

Every relevant fix or optimization comes with evidence on what applies to it:
time, memory and stack; scaling with size and complexity; visual and semantic
integrity; behaviour under pressure; leaks and regressions; concurrency; and
Linux against AROS. Host results alone qualify nothing on AROS, and a sweep of
single characters is evidence of robustness, not proof about every Unicode
combination.
