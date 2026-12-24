#!/bin/sh
# Native check of local pictures: drawn in their places, smaller in a narrow
# window, as a link, in a document that is linked to; the alternative text for a
# file that is missing, damaged, too large or not on this computer; and opening
# and closing again and again. On x86_64, or on m68k in Amiberry, there on a
# screen of 16 colours.
#
# usage: tests/aros/local.sh      (after `make deps`; cairo and bidi: native/ports/build.sh)
#   TARGET, PROFILES, BUILD_ONLY  as in links.sh
set -eu
cd "$(dirname "$0")/../.."
root=$PWD cpu=${TARGET:-x86_64}
case $cpu in
x86_64) pair=hosted-x86_64; obj=build/aros; run=$root/build/aros-local-pictures; limit=150; quiet= ;;
m68k) pair=amiga-m68k; obj=build/aros-m68k; run=$root/build/aros-local-pictures-m68k; limit=600; quiet=-Wno-volatile-register-var ;;
*) echo "TARGET is x86_64 or m68k" >&2; exit 2 ;;
esac
[ $cpu = x86_64 ] && profiles=${PROFILES:-native cairo bidi} || profiles=${PROFILES:-native}
pair=$(realpath -e "$HOME/aros-sdk/$pair/current"); tool=$pair/bin/$cpu-aros-
"$HOME/aros-sdk/tools/disk-check.sh" "$root/build"
mkdir -p $obj
for p in $profiles; do
	make -j4 -f native/Makefile PROFILE=$p PAIR="$pair" PREFIX="$tool" BUILD=$obj MODULE_DEFS="$quiet"
done
"${tool}gcc" -O2 -Wall -Wextra -Wno-pointer-sign $quiet -Werror -Inative tests/aros/dtview.c -o $obj/dtview-local
[ "${BUILD_ONLY:-0}" = 0 ] || exit 0
rm -rf "$run"
for p in $profiles; do
	i=$run/$p/inputs
	mkdir -p "$i/C" "$i/S" "$i/out" "$i/new" "$i/Classes/DataTypes" "$i/docs/img" "$i/docs/sub" "$run/$p/upper" "$run/$p/ovl-work" "$run/$p/merged"
	cp $obj/dtview-local "$i/C/dtview"
	cp $obj/$p/markdown/markdown.datatype "$i/Classes/DataTypes/"; cp $obj/$p/markdown/Markdown "$i/new/"
	cp tests/fixtures/pictures.md tests/fixtures/square.png "$i/docs/"
	python3 tests/aros/viewing.py pictures "$i/docs"
	{
		echo 'FailAt 21'; echo 'Stack 262144'
		[ $cpu = x86_64 ] || echo 'Wait 5'
		echo 'Copy SYS:new/Markdown DEVS:DataTypes/'
		echo 'AddDataTypes REFRESH >NIL:'
		[ $cpu = x86_64 ] || { echo 'Run >SYS:out/screen.txt C:dtview screen 4'; echo 'Wait 3'; }
		echo "C:dtview depicted SYS:docs/pictures.md $p"
		echo 'C:dtview >SYS:out/stress.txt stress SYS:docs/pictures.md 10'
		echo 'Echo done >SYS:out/done.log'
		[ $cpu = m68k ] || echo 'Shutdown'
	} > "$i/S/amdt-run"
	printf 'Run >NIL: Execute S:amdt-run\n' > "$i/S/User-Startup"
	tests/aros/guest.sh "$run/$p" "$pair" $limit > "$run/$p/guest.log" 2>&1 &
done
wait
python3 tests/aros/viewing.py checkpictures "$run" $profiles
