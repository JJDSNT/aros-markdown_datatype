#!/bin/sh
# Native check on hosted x86_64: portable core tests and type detection.
# Builds with the aros-sdk `current` pair and boots one guest composed as an
# overlay: the reference image and inputs are read-only layers, the run writes
# only to its own upper layer (aros-sdk POLICY section 6).
#
# usage: tests/aros/run.sh            (after `make deps`)
#   CREATEDTDESC  AROS host tool that compiles .dtd files
#   AROS_RUN_TIMEOUT  seconds before the guest is killed (default 180)
set -eu
cd "$(dirname "$0")/../.."
root=$PWD
pair=$(realpath -e "$HOME/aros-sdk/hosted-x86_64/current")
tool=${CREATEDTDESC:-$HOME/aros-build-sdk-37ec9a9/bin/linux-x86_64/tools/createdtdesc}
obj=build/aros
run=$root/build/aros-run
tests="test-amdt test-layout test-interaction test-display"
[ -x "$tool" ] || { echo "createdtdesc not found: set CREATEDTDESC" >&2; exit 2; }
"$HOME/aros-sdk/tools/disk-check.sh" "$root/build"

targets=; for t in $tests amdt-dump; do targets="$targets $obj/$t"; done
make -j4 BUILD=$obj CC="$pair/bin/x86_64-aros-gcc" AR="$pair/bin/x86_64-aros-ar" $targets
make -j4 BUILD=build/host build/host/amdt-dump
"$pair/bin/x86_64-aros-gcc" -O2 -Wall -Wextra -Wno-pointer-sign -Werror tests/aros/dtprobe.c -o $obj/dtprobe

rm -rf "$run"
mkdir -p "$run/inputs/C" "$run/inputs/S" "$run/inputs/out" "$run/inputs/new" \
	"$run/upper" "$run/ovl-work" "$run/merged"
for t in $tests amdt-dump dtprobe; do cp "$obj/$t" "$run/inputs/C/"; done
cp tests/fixtures/render.md "$run/inputs/render.md"
python3 tests/aros/detection.py make "$run/inputs/cases"
(cd "$run/inputs/new" && "$tool" "$root/native/Markdown.dtd")
[ -s "$run/inputs/new/Markdown" ]
{
	echo 'FailAt 21'
	echo 'Stack 262144'
	for t in $tests; do
		echo "C:$t >SYS:out/$t.txt"
		echo "Echo >SYS:out/$t.rc \$RC"
	done
	echo 'C:amdt-dump >SYS:out/render.json SYS:render.md'
	echo 'C:dtprobe >SYS:out/before.txt SYS:cases/list'
	echo 'Echo >SYS:one SYS:cases/english.md'
	echo 'C:dtprobe >SYS:out/open-before.txt SYS:one OPEN'
	echo 'Copy SYS:new/Markdown DEVS:DataTypes/'
	echo 'AddDataTypes REFRESH >SYS:out/adddatatypes.txt'
	echo 'C:dtprobe >SYS:out/after.txt SYS:cases/list'
	# Known gap until markdown.datatype exists: record what opening does.
	echo 'C:dtprobe >SYS:out/open.txt SYS:one OPEN'
	echo 'Echo done >SYS:out/done.log'
	echo 'Shutdown'
} > "$run/inputs/S/amdt-run"
printf 'Run >NIL: Execute S:amdt-run\n' > "$run/inputs/S/User-Startup"
{
	echo "pair=$pair"
	(cd "$run/inputs" && find . -type f -exec sha256sum {} + | sort -k2)
} > "$run/manifest.txt"

unshare --user --map-current-user --keep-caps --mount sh -eu -c '
	run=$1; image=$2
	mount -t overlay overlay \
		-o "lowerdir=$run/inputs:$image,upperdir=$run/upper,workdir=$run/ovl-work" "$run/merged"
	cd "$run/merged"
	rc=0
	timeout "$3" xvfb-run -a boot/linux/AROSBootstrap > "$run/serial.log" 2>&1 || rc=$?
	echo "bootstrap_rc=$rc" >> "$run/manifest.txt"
' sh "$run" "$pair/guest" "${AROS_RUN_TIMEOUT:-180}"
rm -rf "$run/ovl-work" "$run/merged"

out=$run/upper/out; rc=0
[ -f "$out/done.log" ] || { echo "guest did not finish; see $run/serial.log" >&2; exit 1; }
for t in $tests; do
	if [ "$(tr -d '\r\n ' < "$out/$t.rc")" = 0 ]; then echo "PASS $t: $(tail -n 1 "$out/$t.txt")"
	else echo "FAIL $t (rc $(cat "$out/$t.rc")): $(tail -n 3 "$out/$t.txt")"; rc=1; fi
done
build/host/amdt-dump tests/fixtures/render.md > "$run/host.json"
if cmp -s "$run/host.json" "$out/render.json"; then echo "PASS semantic JSON identical on host and AROS"
else echo "FAIL semantic JSON differs: $run/host.json $out/render.json"; rc=1; fi
python3 tests/aros/detection.py check "$out/before.txt" "$out/after.txt" || rc=1
echo "note: opening before the descriptor: $(cut -f2,6 "$out/open-before.txt")"
echo "note: opening with descriptor, no class: $(cut -f2,6 "$out/open.txt")"
exit $rc
