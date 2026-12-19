#!/bin/sh
# Measure the class itself (dtview cost) in one guest: every document shown as
# text and as the rich view. Nothing else may run.
# usage: research/compositor-comparison/class.sh NAME NATIVE-DIR FILE.md...
#   NATIVE-DIR holds markdown.datatype and Markdown, e.g. build/aros/native/markdown
#   results: build/comparison-aros/class-NAME/{results.txt,serial.log}
set -eu
cd "$(dirname "$0")/../.."
name=$1 native=$2; shift 2
pair=$(realpath -e "$HOME/aros-sdk/hosted-x86_64/current")
"$HOME/aros-sdk/tools/disk-check.sh" "$PWD/build"
run=$PWD/build/comparison-aros/class-$name; rm -rf "$run"
mkdir -p "$run/inputs/C" "$run/inputs/S" "$run/inputs/out" "$run/inputs/Classes/DataTypes" "$run/inputs/new" \
	"$run/upper/data" "$run/ovl-work" "$run/merged"
"$pair/bin/x86_64-aros-gcc" -O2 -Wno-pointer-sign -Inative tests/aros/dtview.c -o "$run/inputs/C/dtview"
"$pair/bin/x86_64-aros-gcc" -O2 -Wall -Wno-pointer-sign research/compositor-comparison/drawing.c -o "$run/inputs/C/drawing"
cp "$native/markdown.datatype" "$run/inputs/Classes/DataTypes/"
cp "$native/Markdown" "$run/inputs/new/"
cp "$@" "$run/upper/data/"
{
	echo 'FailAt 100'; echo 'Stack 262144'
	echo 'Copy SYS:new/Markdown DEVS:DataTypes/'
	echo 'AddDataTypes REFRESH >NIL:'
	echo 'C:drawing >SYS:out/cost.txt'
	echo 'SetEnv MarkdownFonts none'
	for f in "$@"; do echo "C:dtview cost >>SYS:out/cost.txt SYS:data/$(basename "$f")"; done
	echo 'UnSetEnv MarkdownFonts'
	for f in "$@"; do echo "C:dtview cost >>SYS:out/cost.txt SYS:data/$(basename "$f")"; done
	echo 'Echo done >SYS:out/done.log'; echo 'Shutdown'
} > "$run/inputs/S/class-run"
printf 'Run >NIL: Execute S:class-run\n' > "$run/inputs/S/User-Startup"
tests/aros/guest.sh "$run" "$pair" "${COSTS_TIMEOUT:-600}"
cat "$run/upper/out/cost.txt" | tee "$run/results.txt"
# With trace.py in the class: the median time of each step, in ms, by document
# and mode. The clock is the processor's cycle counter.
khz=$(awk -F: '/cpu MHz/ { printf "%d", $2 * 1000; exit }' /proc/cpuinfo)
python3 -I research/compositor-comparison/steps.py "$run/serial.log" "$khz" "$@" | tee -a "$run/results.txt"
test -f "$run/upper/out/done.log"
