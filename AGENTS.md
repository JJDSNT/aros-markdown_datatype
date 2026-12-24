# Development instructions

AROS toolchains, SDKs and working rules live in `~/aros-sdk` (own git repository). Follow `~/aros-sdk/POLICY.md` and `~/aros-sdk/WORKFLOW.md`; read and update `~/aros-sdk/WORKSPACES.md` before creating, switching, building in, testing with or deleting any AROS worktree, build, image or shared host resource. Work only in directories your agent owns.

Project notes:

- `docs/native-next.md` is the work-order checklist; the R0-R6 gates it references stay authoritative. Host success is not a native gate pass.
- `docs/build.md` is how others build the class (`make setup`, `make datatype`, `mmakefile.src`); keep the list of files in `mmakefile.src` equal to those of `Makefile` and `native/Makefile`. The tests in AROS take genmodule from `build/pair/tools`, made by `make setup`.
- `make test` needs no AROS SDK. `tests/aros/run.sh` is the native check of the core, detection and the text contingency, `tests/aros/rich.sh` of the rich view (it measures time, so run it alone), `tests/aros/drawn.sh` of the view of `native`, also with `TARGET=m68k`, `tests/aros/links.sh` of links to the web, `tests/aros/documents.sh` of links to other documents, `tests/aros/local.sh` of local pictures, `tests/aros/answers.sh` of what the user is told, `tests/aros/search.sh` of the search; builds and runs stay in the ignored `build/`.
- `upstream/` holds the patches this project offers to AROS and contrib, and is their source: change and check them there first (`upstream/series.py check`), then the branch. This repository must need nothing that exists only in a fork.
