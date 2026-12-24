#!/bin/sh
# Native check of links to the web and to mail (openurl.library), in the view and
# in the text, on x86_64 or on m68k in Amiberry. The library of the image starts
# our own "browser" and "mailer", which write down the address they get; it is
# also taken away, to see that the user is told.
#
# usage: tests/aros/links.sh      (after `make deps`; cairo and bidi: native/ports/build.sh)
#   TARGET        x86_64 (default) or m68k
#   PROFILES      default "native cairo bidi", on m68k native
#   BUILD_ONLY=1  stop before the guests
set -eu
cd "$(dirname "$0")/../.."
root=$PWD cpu=${TARGET:-x86_64}
case $cpu in
x86_64) pair=hosted-x86_64; obj=build/aros; run=$root/build/aros-links; limit=100; quiet= ;;
m68k) pair=amiga-m68k; obj=build/aros-m68k; run=$root/build/aros-links-m68k; limit=600; quiet=-Wno-volatile-register-var ;;
*) echo "TARGET is x86_64 or m68k" >&2; exit 2 ;;
esac
[ $cpu = x86_64 ] && profiles=${PROFILES:-native cairo bidi} || profiles=${PROFILES:-native}
pair=$(realpath -e "$HOME/aros-sdk/$pair/current"); tool=$pair/bin/$cpu-aros-
"$HOME/aros-sdk/tools/disk-check.sh" "$root/build"
mkdir -p $obj
for p in $profiles; do
	make -j4 -f native/Makefile PROFILE=$p PAIR="$pair" PREFIX="$tool" BUILD=$obj MODULE_DEFS="$quiet"
done
"${tool}gcc" -O2 -Wall -Wextra -Wno-pointer-sign $quiet -Werror -Inative tests/aros/dtview.c -o $obj/dtview-links
[ "${BUILD_ONLY:-0}" = 0 ] || exit 0
rm -rf "$run"
for p in $profiles; do
	i=$run/$p/inputs
	mkdir -p "$i/C" "$i/S" "$i/out" "$i/new" "$i/Classes/DataTypes" "$run/$p/upper" "$run/$p/ovl-work" "$run/$p/merged"
	cp $obj/dtview-links "$i/C/dtview"
	cp $obj/$p/markdown/markdown.datatype "$i/Classes/DataTypes/"; cp $obj/$p/markdown/Markdown "$i/new/"
	cat > "$i/web.md" <<'M'
[The first link](https://example.org/a?b=1&c=2#d)

- [letters](https://example.org/é)
- [signs](<http://example.org/*$x|y>)
- [mail](mailto:a@example.org?subject=x%20y)
- [mail that breaks out](mailto:a@example.org?subject=x%2A&body=%7Crun)
- [script](javascript:alert(1))
- [file](file:///tmp/x)
- [another document](other.md)
M
	{
		echo 'FailAt 21'; echo 'Stack 262144'
		[ $cpu = x86_64 ] || echo 'Wait 5'
		echo 'Copy SYS:new/Markdown DEVS:DataTypes/'
		echo 'AddDataTypes REFRESH >NIL:'
		echo 'Rename SYS:Libs/openurl.library SYS:Libs/openurl.away'
		echo 'C:dtview >SYS:out/links.txt weblinks SYS:web.md view missing'
		echo 'SetEnv MarkdownFonts none'
		echo 'C:dtview >>SYS:out/links.txt weblinks SYS:web.md text missing'
		echo 'UnSetEnv MarkdownFonts'
		echo 'Rename SYS:Libs/openurl.away SYS:Libs/openurl.library'
		echo 'C:dtview >>SYS:out/links.txt weblinks SYS:web.md view open'
		echo 'SetEnv MarkdownFonts none'
		echo 'C:dtview >>SYS:out/links.txt weblinks SYS:web.md text open'
		echo 'Echo done >SYS:out/done.log'
		[ $cpu = m68k ] || echo 'Shutdown'
	} > "$i/S/amdt-run"
	printf 'Run >NIL: Execute S:amdt-run\n' > "$i/S/User-Startup"
	tests/aros/guest.sh "$run/$p" "$pair" $limit > "$run/$p/guest.log" 2>&1 &
done
wait
python3 tests/aros/viewing.py checklinks "$run" $profiles
