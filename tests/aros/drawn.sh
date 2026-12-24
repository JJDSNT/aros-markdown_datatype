#!/bin/sh
# Check of the view that native/gfxview.c draws with graphics.library, on hosted
# x86_64 or on m68k in Amiberry: the guest compares what scrolling and selecting
# leave on the window with a new drawing. Three guests at the same time.
#
# usage: tests/aros/drawn.sh      (after `make deps`)
#   TARGET        x86_64 (default) or m68k
#   PROFILE       the profile that has the view (default native)
#   AROS_RUN_TIMEOUT  seconds before a guest is killed (default 240, m68k 1500)
set -eu
cd "$(dirname "$0")/../.."
root=$PWD cpu=${TARGET:-x86_64} profile=${PROFILE:-native}
case $cpu in
x86_64) pair=hosted-x86_64; obj=build/aros; run=$root/build/aros-drawn; limit=240; quiet= ;;
m68k) pair=amiga-m68k; obj=build/aros-m68k; run=$root/build/aros-drawn-m68k; limit=1500; quiet=-Wno-volatile-register-var ;;
*) echo "TARGET is x86_64 or m68k" >&2; exit 2 ;;
esac
pair=$(realpath -e "$HOME/aros-sdk/$pair/current")
tool=$pair/bin/$cpu-aros-
"$HOME/aros-sdk/tools/disk-check.sh" "$root/build"
make -j4 -f native/Makefile PROFILE=$profile PAIR="$pair" PREFIX="$tool" BUILD=$obj MODULE_DEFS="$quiet"
make -j4 -f native/Makefile PROFILE=$profile PAIR="$pair" PREFIX="$tool" BUILD=$obj MODULE=mdfault \
	DESCRIPTOR=tests/aros/Mdfault.dtd MODULE_DEFS="-DAMDT_TEST_FAULTS $quiet"
"${tool}gcc" -O2 -Wall -Wextra -Wno-pointer-sign $quiet -Werror -Inative tests/aros/dtview.c -o $obj/$profile/dtview
make -s BUILD=build/host build/host/libamdt.a
gcc -O2 -Wall -Wextra -Werror -Iinclude tests/aros/host_ftxt.c build/host/libamdt.a -o $obj/$profile/host-ftxt

[ "${BUILD_ONLY:-0}" = 0 ] || exit 0
rm -rf "$run"
mkdir -p "$run/inputs/C" "$run/inputs/S" "$run/inputs/out" "$run/inputs/new" "$run/inputs/Classes/DataTypes" "$run/upper/out"
cp $obj/$profile/dtview "$run/inputs/C/"
cp $obj/$profile/markdown/markdown.datatype $obj/$profile/mdfault/mdfault.datatype "$run/inputs/Classes/DataTypes/"
cp $obj/$profile/markdown/Markdown $obj/$profile/mdfault/Mdfault "$run/inputs/new/"
python3 tests/aros/viewing.py rich "$run/inputs"
part() {
	mkdir -p "$run/$1/upper" "$run/$1/ovl-work" "$run/$1/merged"
	cp -al "$run/inputs" "$run/$1/inputs"
	{
		echo 'FailAt 21'; echo 'Stack 262144'
		[ $cpu = x86_64 ] || echo 'Wait 5' # the desktop still opens
		echo 'Copy SYS:new/Markdown DEVS:DataTypes/'
		echo 'Copy SYS:new/Mdfault DEVS:DataTypes/'
		echo 'AddDataTypes REFRESH >NIL:'
		cat
		echo 'Echo done >SYS:out/done.log'
		[ $cpu = m68k ] || echo 'Shutdown'
	} > "$run/$1/inputs/S/amdt-run"
	printf 'Run >NIL: Execute S:amdt-run\n' > "$run/$1/inputs/S/User-Startup"
	echo "pair=$pair" > "$run/$1/manifest.txt"
}
{
	echo 'C:dtview >SYS:out/look-default.txt look SYS:rich.md default'
	echo 'C:dtview >SYS:out/look-arial.txt look SYS:rich.md arial arial.font 13'
	echo 'C:dtview cost >SYS:out/cost.txt SYS:rich.md'
	echo 'C:dtview cost >>SYS:out/cost.txt SYS:big.md'
} | part look
{
	echo 'C:dtview flush >SYS:out/flush.txt SYS:rich.mdfault mdfault.datatype'
	echo 'C:dtview flush >>SYS:out/flush.txt SYS:rich.md markdown.datatype'
	# After the counts of flush: it leaves the module with the fonts in it.
	echo 'C:dtview richfaults SYS:rich.mdfault'
	echo 'C:dtview >SYS:out/stress.txt stress SYS:rich.md 20'
	echo 'C:dtview >>SYS:out/stress.txt stress SYS:big.md 10'
	echo 'C:dtview >>SYS:out/stress.txt stress SYS:deep.md 3'
} | part memory
{
	echo 'C:dtview several SYS:rich.md SYS:big.md SYS:world.md'
	echo 'Run >NIL: SYS:Utilities/MultiView SYS:rich.md'
	echo 'C:dtview window rich.md'
	echo 'C:dtview keys rich.md 2'
	echo 'Copy CLIPS: SYS:out/clips-keys ALL QUIET'
} | part keys
for p in look memory keys; do tests/aros/guest.sh "$run/$p" "$pair" "${AROS_RUN_TIMEOUT:-$limit}" & done
wait
rc=0
for p in look memory keys; do
	[ -f "$run/$p/upper/out/done.log" ] || { echo "FAIL guest $p did not finish; see $run/$p/serial.log" >&2; rc=1; }
	cp -r "$run/$p/upper/out/." "$run/upper/out/" 2>/dev/null || true
	mv "$run/$p"/*.png "$run/" 2>/dev/null || true
done
python3 tests/aros/viewing.py checkdrawn "$run" $obj/$profile/host-ftxt || rc=1
echo "screenshots: $run/*.png"
exit $rc
