#!/bin/sh
# Native check on hosted x86_64, or on m68k in Amiberry: portable core tests, type detection and
# markdown.datatype showing text, in a window and in MultiView.
# Builds with the aros-sdk `current` pair and boots three guests at the same
# time, each an overlay: the reference image and inputs are read-only layers,
# a guest writes only to its own upper layer (aros-sdk POLICY section 6).
#
# usage: tests/aros/run.sh            (after `make deps` and native/ports/build.sh aros)
#   AROS_TOOLS    directory with the AROS host tools genmodule and createdtdesc
#   TARGET        x86_64 (default), or m68k with PROFILE=native
#   PROFILE       native, cairo or bidi (default)
#   BUILD_ONLY=1  stop before the guest
#   TEXT_DATATYPE  a text.datatype to use in place of the one of the image
#   AROS_RUN_TIMEOUT  seconds before a guest is killed (default 240, m68k 600)
set -eu
cd "$(dirname "$0")/../.."
root=$PWD
cpu=${TARGET:-x86_64}
profile=${PROFILE:-bidi}
case $cpu in
x86_64) pair=hosted-x86_64; obj=build/aros; run=$root/build/aros-run-$profile; limit=240; quiet= ;;
m68k) pair=amiga-m68k; obj=build/aros-m68k; run=$root/build/aros-run-m68k-$profile; limit=600
	quiet=-Wno-volatile-register-var ;; # the call macros of AROS
*) echo "TARGET is x86_64 or m68k" >&2; exit 2 ;;
esac
pair=$(realpath -e "$HOME/aros-sdk/$pair/current")
tool=$pair/bin/$cpu-aros-
tests="test-amdt test-layout test-interaction test-display test-textrows"
"$HOME/aros-sdk/tools/disk-check.sh" "$root/build"

targets=; for t in $tests amdt-dump; do targets="$targets $obj/$t"; done
make -j4 BUILD=$obj CC="${tool}gcc" AR="${tool}ar" $targets
make -j4 BUILD=build/host build/host/amdt-dump build/host/test-textrows
make -f native/Makefile PROFILE=$profile PAIR="$pair" PREFIX="$tool" BUILD=$obj MODULE_DEFS="$quiet"
make -f native/Makefile PROFILE=$profile PAIR="$pair" PREFIX="$tool" BUILD=$obj MODULE=mdfault \
	DESCRIPTOR=tests/aros/Mdfault.dtd MODULE_DEFS="-DAMDT_TEST_FAULTS $quiet"
for t in dtprobe dtview; do
	"${tool}gcc" -O2 -Wall -Wextra -Wno-pointer-sign $quiet -Werror -Inative tests/aros/$t.c -o $obj/$profile/$t
done
gcc -O2 -Wall -Wextra -Werror -Iinclude tests/aros/host_ftxt.c build/host/libamdt.a -o $obj/$profile/host-ftxt

[ "${BUILD_ONLY:-0}" = 0 ] || exit 0
rm -rf "$run"
mkdir -p "$run/inputs/C" "$run/inputs/S" "$run/inputs/out" "$run/inputs/new" \
	"$run/inputs/Classes/DataTypes" "$run/upper/out"
for t in $tests amdt-dump $profile/dtprobe $profile/dtview; do cp "$obj/$t" "$run/inputs/C/"; done
cp tests/fixtures/render.md "$run/inputs/render.md"
python3 tests/aros/detection.py make "$run/inputs/cases"
python3 tests/aros/viewing.py make "$run/inputs"
cp $obj/$profile/markdown/Markdown $obj/$profile/mdfault/Mdfault "$run/inputs/new/"
cp $obj/$profile/markdown/markdown.datatype $obj/$profile/mdfault/mdfault.datatype \
	"$run/inputs/Classes/DataTypes/"
[ -z "${TEXT_DATATYPE:-}" ] || cp "$TEXT_DATATYPE" "$run/inputs/Classes/DataTypes/text.datatype"
# part NAME: the commands of one guest, from standard input
part() {
	mkdir -p "$run/$1/upper" "$run/$1/ovl-work" "$run/$1/merged"
	cp -al "$run/inputs" "$run/$1/inputs"
	{
		echo 'FailAt 21'
		echo 'Stack 262144'
		# The view of the class off: this run is about the text it falls back to,
		# which also prints and copies. tests/aros/rich.sh is about the view.
		echo 'SetEnv MarkdownFonts none'
		[ $cpu = x86_64 ] || echo 'Wait 5' # the desktop still opens
		cat
		echo 'Echo done >SYS:out/done.log'
		[ $cpu = m68k ] || echo 'Shutdown'
	} > "$run/$1/inputs/S/amdt-run"
	printf 'Run >NIL: Execute S:amdt-run\n' > "$run/$1/inputs/S/User-Startup"
	{
		echo "pair=$pair"
		(cd "$run/$1/inputs" && find . -type f -exec sha256sum {} + | sort -k2)
	} > "$run/$1/manifest.txt"
}
{
	for t in $tests; do
		echo "C:$t >SYS:out/$t.txt"
		echo "Echo >SYS:out/$t.rc \$RC"
	done
	echo 'C:amdt-dump >SYS:out/render.json SYS:render.md'
	echo 'C:dtprobe >SYS:out/before.txt SYS:cases/list'
	echo 'Copy SYS:new/Markdown DEVS:DataTypes/'
	echo 'AddDataTypes REFRESH >SYS:out/adddatatypes.txt'
	echo 'C:dtprobe >SYS:out/after.txt SYS:cases/list'
	echo 'C:dtprobe >SYS:out/open.txt SYS:open/list OPEN'
} | part core
{
	echo 'Copy SYS:new/Markdown DEVS:DataTypes/'
	echo 'AddDataTypes REFRESH >SYS:out/adddatatypes.txt'
	echo 'C:dtview view SYS:large.md large'
	echo 'C:dtview view SYS:view.md view'
	echo 'Copy CLIPS: SYS:out/clips ALL QUIET'
	echo 'C:dtview copy SYS:world.md SYS:out/world.iff'
	echo 'Copy CLIPS: SYS:out/clips-world ALL QUIET'
	echo 'C:dtview copy SYS:norows.md SYS:out/norows.iff'
	echo 'Copy CLIPS: SYS:out/clips-none ALL QUIET'
	echo 'C:dtview >SYS:out/stress.txt stress SYS:view.md 20'
	echo 'C:dtview >>SYS:out/stress.txt stress SYS:large.md 10'
	echo 'C:dtview print SYS:view.md print'
	echo 'C:dtview >SYS:out/clip.txt clip SYS:view.md'
	echo 'Copy SYS:new/Mdfault DEVS:DataTypes/'
	echo 'AddDataTypes REFRESH >NIL:'
	echo 'C:dtview >SYS:out/faults.txt faults SYS:view.mdfault'
} | part view
{
	echo 'Copy SYS:new/Markdown DEVS:DataTypes/'
	echo 'AddDataTypes REFRESH >SYS:out/adddatatypes.txt'
	echo 'C:dtview view SYS:wide.md wide "Vera Sans.font" 16'
	echo 'C:dtview mouse SYS:view.md SYS:short.md SYS:norows.md'
	echo 'C:dtview links SYS:links.md'
	echo 'Run >NIL: SYS:Utilities/MultiView SYS:links.md'
	echo 'C:dtview window links.md'
	echo 'C:dtview linkkeys links.md 4'
	echo 'Run >NIL: SYS:Utilities/MultiView SYS:view.md'
	echo 'C:dtview window view.md'
	echo 'Echo >SYS:out/multiview.rc $RC'
	echo 'C:dtview shot multiview'
	echo 'Run >NIL: SYS:Utilities/MultiView SYS:wide.md FONTNAME "Vera Sans" FONTSIZE 18'
	echo 'C:dtview window wide.md'
	echo 'C:dtview shot multiview-font'
} | part input

for p in core view input; do
	tests/aros/guest.sh "$run/$p" "$pair" "${AROS_RUN_TIMEOUT:-$limit}" &
done
wait
rc=0
for p in core view input; do
	[ -f "$run/$p/upper/out/done.log" ] || { echo "FAIL guest $p did not finish; see $run/$p/serial.log" >&2; rc=1; }
	cp -r "$run/$p/upper/out/." "$run/upper/out/" 2>/dev/null || true
	mv "$run/$p"/*.png "$run/" 2>/dev/null || true
done

out=$run/upper/out
for t in $tests; do
	if [ "$(tr -d '\r\n ' < "$out/$t.rc")" = 0 ] && tail -n 1 "$out/$t.txt" | grep -q ' passed$'; then echo "PASS $t: $(tail -n 1 "$out/$t.txt")"
	else echo "FAIL $t (rc $(cat "$out/$t.rc")): $(tail -n 3 "$out/$t.txt")"; rc=1; fi
done
build/host/amdt-dump tests/fixtures/render.md > "$run/host.json"
if cmp -s "$run/host.json" "$out/render.json"; then echo "PASS semantic JSON identical on host and AROS"
else echo "FAIL semantic JSON differs: $run/host.json $out/render.json"; rc=1; fi
python3 tests/aros/detection.py check "$out/before.txt" "$out/after.txt" || rc=1
python3 tests/aros/viewing.py check "$run/inputs" "$out" build/host/test-textrows $obj/$profile/host-ftxt || rc=1
echo "screenshots: $run/*.png"
exit $rc
