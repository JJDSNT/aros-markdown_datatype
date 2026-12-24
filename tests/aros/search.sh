#!/bin/sh
# Native check of the search, in MultiView, by its menu and the window that asks,
# in the view and in the text, on x86_64 or on m68k in Amiberry.
#
# usage: tests/aros/search.sh      (after `make deps`; cairo and bidi: native/ports/build.sh)
#   TARGET, PROFILES, BUILD_ONLY  as in links.sh
set -eu
cd "$(dirname "$0")/../.."
root=$PWD cpu=${TARGET:-x86_64}
case $cpu in
x86_64) pair=hosted-x86_64; obj=build/aros; run=$root/build/aros-search; limit=100; quiet= ;;
m68k) pair=amiga-m68k; obj=build/aros-m68k; run=$root/build/aros-search-m68k; limit=600; quiet=-Wno-volatile-register-var ;;
*) echo "TARGET is x86_64 or m68k" >&2; exit 2 ;;
esac
[ $cpu = x86_64 ] && profiles=${PROFILES:-native cairo bidi} || profiles=${PROFILES:-native}
pair=$(realpath -e "$HOME/aros-sdk/$pair/current"); tool=$pair/bin/$cpu-aros-
"$HOME/aros-sdk/tools/disk-check.sh" "$root/build"
mkdir -p $obj
for p in $profiles; do
	make -j4 -f native/Makefile PROFILE=$p PAIR="$pair" PREFIX="$tool" BUILD=$obj MODULE_DEFS="$quiet"
done
"${tool}gcc" -O2 -Wall -Wextra -Wno-pointer-sign $quiet -Werror -Inative tests/aros/dtview.c -o $obj/dtview-search
[ "${BUILD_ONLY:-0}" = 0 ] || exit 0
rm -rf "$run"
for p in $profiles; do
	i=$run/$p/inputs
	mkdir -p "$i/C" "$i/S" "$i/out" "$i/new" "$i/Classes/DataTypes" "$run/$p/upper" "$run/$p/ovl-work" "$run/$p/merged"
	cp $obj/dtview-search "$i/C/dtview"
	cp $obj/$p/markdown/markdown.datatype "$i/Classes/DataTypes/"; cp $obj/$p/markdown/Markdown "$i/new/"
	{
		printf '# Search\n\nThe **nee**dle in a style.\n\n'
		for k in $(seq 40); do printf 'Paragraph %d of the text between.\n\n' $k; done
		printf 'The second nee*DLE* is far below.\n'
	} > "$i/find-view.md"
	cp "$i/find-view.md" "$i/find-text.md"
	{
		echo 'FailAt 21'; echo 'Stack 262144'
		[ $cpu = x86_64 ] || echo 'Wait 5'
		echo 'Copy SYS:new/Markdown DEVS:DataTypes/'
		echo 'AddDataTypes REFRESH >NIL:'
		for m in find-view find-text; do
			[ $m = find-view ] || echo 'SetEnv MarkdownFonts none'
			echo "Run >NIL: SYS:Utilities/MultiView SYS:$m.md"
			echo "C:dtview window $m.md"
			echo "C:dtview >>SYS:out/finds.txt finds $m.md $m"
		done
		echo 'Echo done >SYS:out/done.log'
		[ $cpu = m68k ] || echo 'Shutdown'
	} > "$i/S/amdt-run"
	printf 'Run >NIL: Execute S:amdt-run\n' > "$i/S/User-Startup"
	tests/aros/guest.sh "$run/$p" "$pair" $limit > "$run/$p/guest.log" 2>&1 &
done
wait
python3 tests/aros/viewing.py checksearch "$run" $profiles
