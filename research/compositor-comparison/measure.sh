#!/bin/sh
# Measure every path on every document, one at a time, so that nothing competes
# for the processor. Build first. Results go to build/comparison-SIDE/results.txt.
# usage: research/compositor-comparison/measure.sh host|aros FILE.md...
set -eu
cd "$(dirname "$0")/../.."
side=$1; shift
out=build/comparison-$side
jobs() { # the program and the path, in the order of the tables
	echo "plain text"; echo "optimized text"; echo "plain original"; echo "plain unindexed"
	echo "optimized lazy"; echo "plain bidi"; echo "optimized bidi"
	echo "product text"; echo "product bidi"
}
if [ "$side" = host ]; then
	for f in "$@"; do jobs | while read -r v p; do
		printf '%s %s ' "$(basename "$f" .md)" "$v"
		"$out/costs-$v" "$p" build/ports/fonts "$f" || echo
	done; done | tee "$out/results.txt"
	exit 0
fi
pair=$(realpath -e "$HOME/aros-sdk/hosted-x86_64/current")
"$HOME/aros-sdk/tools/disk-check.sh" "$PWD/build"
run=$PWD/$out/run; rm -rf "$run"
mkdir -p "$run/inputs/C" "$run/inputs/S" "$run/inputs/out" "$run/upper/data" "$run/ovl-work" "$run/merged"
for v in plain optimized product; do "$pair/bin/x86_64-aros-strip" --strip-unneeded -o "$run/inputs/C/costs-$v" "$out/costs-$v"; done
cp -r build/ports/fonts "$run/upper/fonts"
cp "$@" "$run/upper/data/"
{
	echo 'FailAt 100'; echo 'Stack 1048576'
	for f in "$@"; do b=$(basename "$f" .md); jobs | while read -r v p; do
		echo "C:costs-$v >SYS:out/$b.$v.$p.txt $p SYS:fonts SYS:data/$b.md"
	done; done
	echo 'Echo done >SYS:out/done.log'; echo 'Shutdown'
} > "$run/inputs/S/costs-run"
printf 'Run >NIL: Execute S:costs-run\n' > "$run/inputs/S/User-Startup"
tests/aros/guest.sh "$run" "$pair" "${COSTS_TIMEOUT:-1500}"
for f in "$@"; do b=$(basename "$f" .md); jobs | while read -r v p; do
	printf '%s %s ' "$b" "$v"; cat "$run/upper/out/$b.$v.$p.txt" 2>/dev/null || echo "$p no result"
done; done | tee "$out/results.txt"
test -f "$run/upper/out/done.log"
