#!/bin/sh
# Native check on hosted x86_64: portable core tests, type detection and
# markdown.datatype in a window and in MultiView.
# Builds with the aros-sdk `current` pair and boots one guest composed as an
# overlay: the reference image and inputs are read-only layers, the run writes
# only to its own upper layer (aros-sdk POLICY section 6).
#
# usage: tests/aros/run.sh            (after `make deps`)
#   AROS_TOOLS    directory with the AROS host tools genmodule and createdtdesc
#   AROS_RUN_TIMEOUT  seconds before the guest is killed (default 240)
set -eu
cd "$(dirname "$0")/../.."
root=$PWD
pair=$(realpath -e "$HOME/aros-sdk/hosted-x86_64/current")
obj=build/aros
run=$root/build/aros-run
tests="test-amdt test-layout test-interaction test-display test-textrows"
"$HOME/aros-sdk/tools/disk-check.sh" "$root/build"

targets=; for t in $tests amdt-dump; do targets="$targets $obj/$t"; done
make -j4 BUILD=$obj CC="$pair/bin/x86_64-aros-gcc" AR="$pair/bin/x86_64-aros-ar" $targets
make -j4 BUILD=build/host build/host/amdt-dump build/host/test-textrows
make -f native/Makefile PAIR="$pair" BUILD=$obj
make -f native/Makefile PAIR="$pair" BUILD=$obj MODULE=mdfault \
	DESCRIPTOR=tests/aros/Mdfault.dtd MODULE_DEFS=-DAMDT_TEST_FAULTS
for t in dtprobe dtview; do
	"$pair/bin/x86_64-aros-gcc" -O2 -Wall -Wextra -Wno-pointer-sign -Werror -Inative tests/aros/$t.c -o $obj/$t
done

rm -rf "$run"
mkdir -p "$run/inputs/C" "$run/inputs/S" "$run/inputs/out" "$run/inputs/new" \
	"$run/inputs/Classes/DataTypes" \
	"$run/upper" "$run/ovl-work" "$run/merged"
for t in $tests amdt-dump dtprobe dtview; do cp "$obj/$t" "$run/inputs/C/"; done
cp tests/fixtures/render.md "$run/inputs/render.md"
python3 tests/aros/detection.py make "$run/inputs/cases"
python3 tests/aros/viewing.py make "$run/inputs"
cp $obj/native/markdown/Markdown $obj/native/mdfault/Mdfault "$run/inputs/new/"
cp $obj/native/markdown/markdown.datatype $obj/native/mdfault/mdfault.datatype \
	"$run/inputs/Classes/DataTypes/"
{
	echo 'FailAt 21'
	echo 'Stack 262144'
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
	echo 'C:dtview view SYS:large.md large'
	echo 'C:dtview view SYS:view.md view'
	echo 'Copy CLIPS: SYS:out/clips ALL QUIET'
	echo 'C:dtview >SYS:out/stress.txt stress SYS:view.md 20'
	echo 'C:dtview >>SYS:out/stress.txt stress SYS:large.md 10'
	echo 'C:dtview print SYS:view.md print'
	echo 'C:dtview >SYS:out/clip.txt clip SYS:view.md'
	echo 'Copy SYS:new/Mdfault DEVS:DataTypes/'
	echo 'AddDataTypes REFRESH >NIL:'
	echo 'C:dtview >SYS:out/faults.txt faults SYS:view.mdfault'
	# From here on C programs may lose their standard output: see
	# "Standard output lost" in docs/aros-bugs-and-limitations.md.
	echo 'C:dtview view SYS:wide.md wide "Vera Sans.font" 16'
	echo 'C:dtview mouse SYS:view.md SYS:short.md SYS:norows.md'
	echo 'Run >NIL: SYS:Utilities/MultiView SYS:view.md'
	echo 'C:dtview window view.md'
	echo 'Echo >SYS:out/multiview.rc $RC'
	echo 'C:dtview shot multiview'
	echo 'Run >NIL: SYS:Utilities/MultiView SYS:wide.md FONTNAME "Vera Sans" FONTSIZE 18'
	echo 'C:dtview window wide.md'
	echo 'C:dtview shot multiview-font'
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
	export run t="$3"
	# The guest asks for a screenshot (empty out/NAME.req) or for mouse input
	# (xdotool arguments in it) and waits for NAME.ok.
	xvfb-run -a sh -c "
		timeout \"\$t\" boot/linux/AROSBootstrap & boot=\$!
		while sleep 0.1; do
			# A crashed guest waits for a user: end it.
			if grep -q \"Program failed\" \"\$run/serial.log\"; then kill \$boot; break; fi
			for q in out/*.req; do
				[ -f \"\$q\" ] || continue
				n=\${q%.req}
				if [ -s \"\$q\" ]; then xdotool \$(cat \"\$q\")
				else sleep 0.3; import -window root \"\$run/\${n#out/}.png\"; fi
				rm \"\$q\"; : > \"\$n.ok\"
			done
		done & watcher=\$!
		rc=0; wait \$boot || rc=\$?
		kill \$watcher 2>/dev/null; exit \$rc" > "$run/serial.log" 2>&1 || rc=$?
	echo "bootstrap_rc=$rc" >> "$run/manifest.txt"
' sh "$run" "$pair/guest" "${AROS_RUN_TIMEOUT:-240}"
rm -rf "$run/ovl-work" "$run/merged"

out=$run/upper/out; rc=0
[ -f "$out/done.log" ] || { echo "guest did not finish; see $run/serial.log" >&2; exit 1; }
for t in $tests; do
	if [ "$(tr -d '\r\n ' < "$out/$t.rc")" = 0 ] && tail -n 1 "$out/$t.txt" | grep -q ' passed$'; then echo "PASS $t: $(tail -n 1 "$out/$t.txt")"
	else echo "FAIL $t (rc $(cat "$out/$t.rc")): $(tail -n 3 "$out/$t.txt")"; rc=1; fi
done
build/host/amdt-dump tests/fixtures/render.md > "$run/host.json"
if cmp -s "$run/host.json" "$out/render.json"; then echo "PASS semantic JSON identical on host and AROS"
else echo "FAIL semantic JSON differs: $run/host.json $out/render.json"; rc=1; fi
python3 tests/aros/detection.py check "$out/before.txt" "$out/after.txt" || rc=1
python3 tests/aros/viewing.py check "$run/inputs" "$out" build/host/test-textrows || rc=1
echo "screenshots: $run/*.png"
exit $rc
