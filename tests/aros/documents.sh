#!/bin/sh
# Native check of links to other documents, in MultiView, with the keys: at a
# heading, back to the document and place, to a footnote and back, what cannot be opened, through an
# assign, a drawer and a link of the file system, in the view and in the text,
# on x86_64 or on m68k in Amiberry.
#
# usage: tests/aros/documents.sh      (after `make deps`; cairo and bidi: native/ports/build.sh)
#   TARGET, PROFILES, BUILD_ONLY  as in links.sh
#   MODES  default "view text"
set -eu
cd "$(dirname "$0")/../.."
root=$PWD cpu=${TARGET:-x86_64}
case $cpu in
x86_64) pair=hosted-x86_64; obj=build/aros; run=$root/build/aros-documents; limit=260; quiet= ;;
m68k) pair=amiga-m68k; obj=build/aros-m68k; run=$root/build/aros-documents-m68k; limit=900; quiet=-Wno-volatile-register-var ;;
*) echo "TARGET is x86_64 or m68k" >&2; exit 2 ;;
esac
[ $cpu = x86_64 ] && profiles=${PROFILES:-native cairo bidi} || profiles=${PROFILES:-native}
pair=$(realpath -e "$HOME/aros-sdk/$pair/current"); tool=$pair/bin/$cpu-aros-
"$HOME/aros-sdk/tools/disk-check.sh" "$root/build"
mkdir -p $obj
for p in $profiles; do
	make -j4 -f native/Makefile PROFILE=$p PAIR="$pair" PREFIX="$tool" BUILD=$obj MODULE_DEFS="$quiet"
done
"${tool}gcc" -O2 -Wall -Wextra -Wno-pointer-sign $quiet -Werror -Inative tests/aros/dtview.c -o $obj/dtview-documents
[ "${BUILD_ONLY:-0}" = 0 ] || exit 0
modes=${MODES:-view text}
rm -rf "$run"
for p in $profiles; do
	i=$run/$p/inputs
	mkdir -p "$i/C" "$i/S" "$i/out" "$i/new" "$i/Classes/DataTypes" "$run/$p/upper" "$run/$p/ovl-work" "$run/$p/merged"
	cp $obj/dtview-documents "$i/C/dtview"
	cp $obj/$p/markdown/markdown.datatype "$i/Classes/DataTypes/"; cp $obj/$p/markdown/Markdown "$i/new/"
	mkdir -p "$i/docs/sub"
	python3 - "$i/docs" $cpu <<'P'
import pathlib, sys
d = pathlib.Path(sys.argv[1])
fill = "".join(f"Paragraph {k} of the text between.\n\n" for k in range(40))
(d / "index.md").write_text("# Index\n\n[inside](#part)\n\n" + fill + "## Part\n\n" + "\n".join(
    f"- [{t}](<{t}>)" for t in ("sub/other.md#second", "nowhere.md", "notes.txt", "sub/other.md#none", "sub/../l%C3%ADngua%20x.md", "../../x.md", "RAM:x.md")) + "\n\n" + fill)
(d / "sub/other.md").write_text("# Other\n\n" + fill + "## Second\n\n[up](../index.md)\n\n" + fill)
(d / "notes.md").write_text("mark[^a]\n\n" + fill + "[^a]: The note.\n")
(d / "sub/far.md").write_text("# Far\n\n[beside](beside.md)\n")
(d / "beside.md").write_text("# Beside the link\n")
(d / "near.md").symlink_to("sub/far.md")
(d / "notes.txt").write_text("no Markdown\n")
# On AROS the name is in ISO-8859-1. The emulator converts it from the UTF-8 of
# the host; the hosted AROS shows the bytes as they are.
(d / ("l\xedngua x.md" if sys.argv[2] == "m68k" else b"l\xedngua x.md".decode("utf-8", "surrogateescape"))).write_text("# Latin\n")
P
	steps='inside=Tab,Return tab=Tab second=Return othertab=Tab up=Return top=BackSpace back=BackSpace missing=Tab,Return notes=Tab,Return none=Tab,Return again=BackSpace latin=Tab,Return home=BackSpace above=Tab,Return volume=Tab,Return first=BackSpace'
	{
		echo 'FailAt 21'; echo 'Stack 262144'
		[ $cpu = x86_64 ] || echo 'Wait 5'
		echo 'Copy SYS:new/Markdown DEVS:DataTypes/'
		echo 'AddDataTypes REFRESH >NIL:'
		echo 'Assign DOCS: SYS:docs'
		for m in $modes; do
			[ $m = view ] || echo 'SetEnv MarkdownFonts none'
			echo 'CD SYS:'
			echo 'Run >NIL: SYS:Utilities/MultiView DOCS:index.md'
			echo 'C:dtview window index.md'
			echo "C:dtview >>SYS:out/moves.txt moves index.md $m $steps"
			echo 'CD SYS:docs/sub'
			echo 'Run >NIL: SYS:Utilities/MultiView other.md'
			echo 'C:dtview window other.md'
			echo "C:dtview >>SYS:out/moves.txt moves other.md $m-cd up=Tab,Return"
			echo 'Run >NIL: SYS:Utilities/MultiView /near.md'
			echo 'C:dtview window near.md'
			echo "C:dtview >>SYS:out/moves.txt moves near.md $m-link beside=Tab,Return"
			echo 'Run >NIL: SYS:Utilities/MultiView DOCS:notes.md'
			echo 'C:dtview window notes.md'
			echo "C:dtview >>SYS:out/moves.txt moves notes.md $m-note mark=Tab note=Return back=BackSpace again=Return way=Tab up=Return"
		done
		echo 'Echo done >SYS:out/done.log'
		[ $cpu = m68k ] || echo 'Shutdown'
	} > "$i/S/amdt-run"
	printf 'Run >NIL: Execute S:amdt-run\n' > "$i/S/User-Startup"
	tests/aros/guest.sh "$run/$p" "$pair" $limit > "$run/$p/guest.log" 2>&1 &
done
wait
python3 tests/aros/viewing.py checkdocuments "$run" "$modes" $profiles
