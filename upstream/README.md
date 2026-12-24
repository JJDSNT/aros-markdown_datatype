# Changes offered to AROS and contrib

These patches are the source of each contribution. A branch in a fork is a copy, made to build or to open a
pull request, and may be thrown away. What each one is for is in
[upstream-contributions.md](../docs/upstream-contributions.md).

| Directory | For | What | Sent |
|---|---|---|---|
| `text-marked-text` | AROS | X1: `TDTM_GETMARKED` of text.datatype | patches 1 and 2 as [2900](https://github.com/aros-development-team/AROS/pull/2900); 3, its Autodoc, not sent |
| `m68k-libgcc-atomics` | AROS | T5: atomic functions of libgcc for m68k | [2901](https://github.com/aros-development-team/AROS/pull/2901) |
| `freetype2-alloc-failure` | AROS | F1, F2, F5: FreeType without memory | no |
| `datatypes-errors` | AROS | D1, D2, D3: errors of datatypes.library | no |
| `md4c` | contrib | X6: a port of MD4C | no; in the owner's fork of contrib |

The commit each is for is in `series.py`; all are commits of the official repositories.

To change one: change its patches here, run `upstream/series.py check NAME` and its test, commit, then bring the
branch up to date. To make a branch again in any clone:

```
git switch -c text-marked-text 8ccf1f6826
git am /path/to/upstream/text-marked-text/*.patch
```

The patches keep the licences of the files they change, not the licence of this repository. Nothing is sent
without the owner's authorization.
