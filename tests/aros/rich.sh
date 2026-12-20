#!/bin/sh
# Native check on hosted x86_64 of the view of markdown.datatype: pictures,
# selection, links and copying equal to the same renderer on the host, several
# objects at once, refused memory, leaks, and MultiView.
#
# usage: tests/aros/rich.sh      (after native/ports/build.sh and tests.sh, host and aros)
#   PROFILE       cairo or bidi (default)
#   BUILD_ONLY=1  stop before the guest
#   AROS_RUN_TIMEOUT  seconds before the guest is killed (default 400)
set -eu
cd "$(dirname "$0")/../.."
root=$PWD
pair=$(realpath -e "$HOME/aros-sdk/hosted-x86_64/current")
profile=${PROFILE:-bidi}
case $profile in
bidi) host=build/render-host bidi=1 ;;
cairo) host=build/render-host-cairo bidi=0 ;;
*) echo "PROFILE=$profile has no rich view" >&2; exit 2 ;;
esac
obj=build/aros; run=$root/build/aros-rich-$profile
# The host takes substitutes from the fonts the guest sees, as the class does.
export AMDT_FONT_CATALOG="$pair/guest/Fonts/TrueType"
"$HOME/aros-sdk/tools/disk-check.sh" "$root/build"

make -j4 -f native/Makefile PROFILE=$profile PAIR="$pair" BUILD=$obj
make -j4 -f native/Makefile PROFILE=$profile PAIR="$pair" BUILD=$obj MODULE=mdfault \
	DESCRIPTOR=tests/aros/Mdfault.dtd MODULE_DEFS=-DAMDT_TEST_FAULTS
for m in markdown mdfault; do python3 tests/aros/module_libraries.py $obj/$profile/$m/$m.datatype "$pair/guest"; done
"$pair/bin/x86_64-aros-gcc" -O2 -Wall -Wextra -Wno-pointer-sign -Werror -Inative tests/aros/dtview.c -o $obj/$profile/dtview
ports="env PKG_CONFIG_LIBDIR=$root/build/ports/host/lib/pkgconfig pkg-config"
make -j4 BUILD=$host BIDI=$bidi HB_CFLAGS="$($ports --cflags harfbuzz)" HB_LIBS= \
	CAIRO_CFLAGS="$($ports --cflags cairo freetype2)" CAIRO_LIBS= $host/libamdt-view.a $host/libamdt.a
gcc -O2 -Wall -Wextra -Iinclude $($ports --cflags cairo) tests/aros/host_view.c $host/libamdt-view.a $host/libamdt.a \
	$($ports --static --libs harfbuzz cairo freetype2) -o $host/host-view
gcc -O2 -Wall -Wextra -Werror -Iinclude tests/aros/host_ftxt.c $host/libamdt.a -o $host/host-ftxt

[ "${BUILD_ONLY:-0}" = 0 ] || exit 0
rm -rf "$run"
mkdir -p "$run/inputs/C" "$run/inputs/S" "$run/inputs/out" "$run/inputs/Classes/DataTypes" \
	"$run/inputs/Devs/DataTypes" "$run/fonts" "$run/upper" "$run/ovl-work" "$run/merged"
# The fonts the class finds in the image, under the names of the host tools.
for f in Sans=VeraSans Sans-Bold=VeraSansBold Sans-Oblique=VeraSansItalic Sans-BoldOblique=VeraSansBoldItalic SansMono=VeraMono; do
	ln -s "$pair/guest/Fonts/TrueType/${f#*=}.ttf" "$run/fonts/DejaVu${f%=*}.ttf"
done
cp $obj/$profile/dtview "$run/inputs/C/"
cp $obj/$profile/markdown/markdown.datatype $obj/$profile/mdfault/mdfault.datatype "$run/inputs/Classes/DataTypes/"
mkdir -p "$run/inputs/new" "$run/inputs/vera" "$run/inputs/fonts"
# A small directory for the faults in the catalogue: Vera, and what the scripts need.
for f in VeraSans VeraSansBold VeraSansItalic VeraSansBoldItalic VeraMono OpenSans-Regular OpenSans-Bold \
	OpenSans-Italic OpenSans-BoldItalic Bellefair-Regular Barlow-Regular WorkSans-Regular; do
	cp "$pair/guest/Fonts/TrueType/$f.ttf" "$run/inputs/fonts/"
done
for f in VeraSans VeraSansBold VeraSansItalic VeraSansBoldItalic VeraMono; do cp "$pair/guest/Fonts/TrueType/$f.ttf" "$run/inputs/vera/"; done
cp $obj/$profile/markdown/Markdown $obj/$profile/mdfault/Mdfault "$run/inputs/new/"
python3 tests/aros/viewing.py rich "$run/inputs"
$host/host-view plan "$run/fonts" "$run/inputs/rich.md" 560 380 > "$run/plan"
cut -f1 "$run/plan" > "$run/inputs/steps"
tabs=$($host/host-view tabs "$run/fonts" "$run/inputs/rich.md" 560 380)
{
	echo 'FailAt 21'
	echo 'Stack 262144'
	echo 'Copy SYS:new/Markdown DEVS:DataTypes/'
	echo 'Copy SYS:new/Mdfault DEVS:DataTypes/'
	echo 'AddDataTypes REFRESH >NIL:'
	echo 'C:dtview >SYS:out/stress.txt stress SYS:rich.md 20'
	echo 'C:dtview >>SYS:out/stress.txt stress SYS:big.md 10'
	echo 'C:dtview fonts >SYS:out/fonts.txt SYS:rich.md'
	echo 'C:dtview cost >SYS:out/cost.txt SYS:rich.md'
	echo 'C:dtview cost >>SYS:out/cost.txt SYS:big.md'
	# One program loads the class, another makes it leave, a third goes on.
	for i in 1 2 3; do
		echo 'C:dtview >>SYS:out/stress.txt stress SYS:rich.md 2'
		echo 'C:dtview expunge >>SYS:out/expunge.txt markdown.datatype'
	done
	# Two other classes tell what AROS itself loses with a class that leaves.
	echo 'C:dtview flush >SYS:out/flush.txt SYS:plain.txt text.datatype'
	echo 'C:dtview flush >>SYS:out/flush.txt SYS:rich.mdfault mdfault.datatype'
	echo 'C:dtview flush >>SYS:out/flush.txt SYS:rich.md markdown.datatype'
	echo 'SetEnv MarkdownFonts none'
	echo 'C:dtview flush >>SYS:out/flush.txt SYS:rich.md markdown.datatype'
	echo 'UnSetEnv MarkdownFonts'
	echo 'C:dtview rich SYS:rich.md SYS:steps'
	echo 'Copy CLIPS: SYS:out/clips ALL QUIET'
	echo 'C:dtview copy SYS:world.md SYS:out/world.iff'
	echo 'Copy CLIPS: SYS:out/clips-world ALL QUIET'
	echo 'C:dtview several SYS:rich.md SYS:big.md SYS:world.md'
	echo 'C:dtview richfaults SYS:rich.mdfault'
	echo 'C:dtview catfaults x'
	echo 'Run >NIL: SYS:Utilities/MultiView SYS:rich.md'
	echo 'C:dtview window rich.md'
	echo 'C:dtview shot multiview'
	echo "C:dtview keys rich.md $tabs"
	echo 'Copy CLIPS: SYS:out/clips-keys ALL QUIET'
	echo 'Echo done >SYS:out/done.log'
	echo 'Shutdown'
} > "$run/inputs/S/amdt-run"
printf 'Run >NIL: Execute S:amdt-run\n' > "$run/inputs/S/User-Startup"
{
	echo "pair=$pair"
	(cd "$run/inputs" && find . -type f -exec sha256sum {} + | sort -k2)
} > "$run/manifest.txt"
tests/aros/guest.sh "$run" "$pair" "${AROS_RUN_TIMEOUT:-400}"

rc=0
[ -f "$run/upper/out/done.log" ] || { echo "guest did not finish; see $run/serial.log" >&2; rc=1; }
python3 tests/aros/viewing.py checkrich "$run" $host/host-view $host/host-ftxt || rc=1
echo "screenshots: $run/*.png"
exit $rc
