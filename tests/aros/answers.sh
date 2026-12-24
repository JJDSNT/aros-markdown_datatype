#!/bin/sh
# Native check of what the class tells the user, in MultiView, on x86_64 or on
# m68k in Amiberry: the target of a link, why one is refused, what was copied and
# what could not be shown, all in the window title; and the look of a target
# under the pointer and held down, in the pictures.
#
# usage: tests/aros/answers.sh      (after `make deps`; cairo and bidi: native/ports/build.sh)
#   TARGET, PROFILES, BUILD_ONLY  as in links.sh
set -eu
cd "$(dirname "$0")/../.."
root=$PWD cpu=${TARGET:-x86_64}
case $cpu in
x86_64) pair=hosted-x86_64; obj=build/aros; run=$root/build/aros-answers; limit=100; quiet= ;;
m68k) pair=amiga-m68k; obj=build/aros-m68k; run=$root/build/aros-answers-m68k; limit=600; quiet=-Wno-volatile-register-var ;;
*) echo "TARGET is x86_64 or m68k" >&2; exit 2 ;;
esac
[ $cpu = x86_64 ] && profiles=${PROFILES:-native cairo bidi} || profiles=${PROFILES:-native}
pair=$(realpath -e "$HOME/aros-sdk/$pair/current"); tool=$pair/bin/$cpu-aros-
"$HOME/aros-sdk/tools/disk-check.sh" "$root/build"
mkdir -p $obj
for p in $profiles; do
	make -j4 -f native/Makefile PROFILE=$p PAIR="$pair" PREFIX="$tool" BUILD=$obj MODULE_DEFS="$quiet"
done
"${tool}gcc" -O2 -Wall -Wextra -Wno-pointer-sign $quiet -Werror -Inative tests/aros/dtview.c -o $obj/dtview-answers
[ "${BUILD_ONLY:-0}" = 0 ] || exit 0
rm -rf "$run"
for p in $profiles; do
	i=$run/$p/inputs
	mkdir -p "$i/C" "$i/S" "$i/out" "$i/new" "$i/Classes/DataTypes" "$run/$p/upper" "$run/$p/ovl-work" "$run/$p/merged"
	cp $obj/dtview-answers "$i/C/dtview"
	cp $obj/$p/markdown/markdown.datatype "$i/Classes/DataTypes/"; cp $obj/$p/markdown/Markdown "$i/new/"
	mkdir -p "$i/noclips/0" "$i/out/clips" # where a clip cannot be written, and where it can
	cat > "$i/view.md" <<'M'
[The first link](https://example.org/first)

- [nowhere](#missing)
- [script](javascript:alert(1))
- [file](other.md)
- [inside](#part)

漢字

```c
int x;
```

## Part
M
	cp "$i/view.md" "$i/text.md"
	{
		echo 'FailAt 21'; echo 'Stack 262144'
		[ $cpu = x86_64 ] || echo 'Wait 5'
		echo 'Copy SYS:new/Markdown DEVS:DataTypes/'
		echo 'AddDataTypes REFRESH >NIL:'
		echo 'Assign CLIPS: SYS:out/clips'
		for m in view text; do
			[ $m = view ] || echo 'SetEnv MarkdownFonts none'
			echo "Run >NIL: SYS:Utilities/MultiView SYS:$m.md"
			echo "C:dtview window $m.md"
			echo "C:dtview >>SYS:out/answers.txt answers $m.md $m"
		done
		echo 'Echo done >SYS:out/done.log'
		[ $cpu = m68k ] || echo 'Shutdown'
	} > "$i/S/amdt-run"
	printf 'Run >NIL: Execute S:amdt-run\n' > "$i/S/User-Startup"
	tests/aros/guest.sh "$run/$p" "$pair" $limit > "$run/$p/guest.log" 2>&1 &
done
wait
python3 tests/aros/viewing.py checkanswers "$run" $profiles
