#!/bin/sh
# Measure the class itself (dtview cost) in one guest: every document shown as
# text and as the rich view. Nothing else may run.
# usage: research/compositor-comparison/class.sh NAME NATIVE-DIR FILE.md...
#   NATIVE-DIR holds markdown.datatype and Markdown, e.g. build/aros/native/markdown
#   results: build/comparison-aros/class-NAME/{results.txt,serial.log}
#   TARGET=m68k  on an emulated A3000 with a screen of 16 bits: see AMIGA in
#                tests/aros/guest.sh. Its clock is emulated too, so there
#                several guests can run at once
set -eu
cd "$(dirname "$0")/../.."
name=$1 native=$2; shift 2
cpu=${TARGET:-x86_64}
case $cpu in
x86_64) system=hosted-x86_64 quiet= ;;
m68k) system=amiga-m68k quiet=-Wno-volatile-register-var AMIGA=a3000; export AMIGA ;;
*) echo "TARGET is x86_64 or m68k" >&2; exit 2 ;;
esac
pair=$(realpath -e "$HOME/aros-sdk/$system/current")
"$HOME/aros-sdk/tools/disk-check.sh" "$PWD/build"
run=$PWD/build/comparison-aros/class-$name; mkdir -p "${run%/*}"
# A guest still running there would remove the files of this one at its end.
exec 9> "$run.lock"; flock -n 9 || { echo "class-$name is still running" >&2; exit 1; }
rm -rf "$run"
mkdir -p "$run/inputs/C" "$run/inputs/S" "$run/inputs/out" "$run/inputs/Classes/DataTypes" "$run/inputs/new" \
	"$run/upper/data" "$run/ovl-work" "$run/merged"
"$pair/bin/$cpu-aros-gcc" $quiet -O2 -Wno-pointer-sign -Inative tests/aros/dtview.c -o "$run/inputs/C/dtview"
"$pair/bin/$cpu-aros-gcc" $quiet -O2 -Wall -Wno-pointer-sign research/compositor-comparison/drawing.c -o "$run/inputs/C/drawing"
# Another class is measured in the same way: its module, if it is not in the
# image, and a descriptor called Markdown that names it.
for m in "$native"/*.datatype; do [ ! -f "$m" ] || cp "$m" "$run/inputs/Classes/DataTypes/"; done
cp "$native/Markdown" "$run/inputs/new/"
cp "$@" "$run/upper/data/"
{
	echo 'FailAt 100'; echo 'Stack 262144'
	echo 'Copy SYS:new/Markdown DEVS:DataTypes/'
	echo 'AddDataTypes REFRESH >NIL:'
	[ $cpu = x86_64 ] || { echo 'Wait 15'; echo 'Run >NIL: C:dtview >SYS:out/screen.txt screen 16'; echo 'Wait 5'; }
	echo 'C:drawing >SYS:out/cost.txt'
	# On m68k a rich profile is measured as such only: its text is that of native.
	case $cpu$native in m68k*/drawn/*|m68k*/cairo/*|m68k*/bidi/*) text= ;; *) text=1 ;; esac
	[ -z "$text" ] || echo 'SetEnv MarkdownFonts none'
	[ -z "$text" ] || for f in "$@"; do echo "C:dtview cost >>SYS:out/cost.txt SYS:data/$(basename "$f")"; done
	[ -z "$text" ] || echo 'UnSetEnv MarkdownFonts'
	case $cpu$native in m68k*/native/*|m68k*/md4a|m68k*/ascii) ;; *) for f in "$@"; do echo "C:dtview cost >>SYS:out/cost.txt SYS:data/$(basename "$f")"; done ;; esac
	echo 'Echo done >SYS:out/done.log'
	[ $cpu = m68k ] || echo 'Shutdown'
} > "$run/inputs/S/class-run"
printf 'Run >NIL: Execute S:class-run\n' > "$run/inputs/S/User-Startup"
tests/aros/guest.sh "$run" "$pair" "${COSTS_TIMEOUT:-600}"
cat "$run/upper/out/cost.txt" | tee "$run/results.txt"
if [ $cpu = m68k ]; then test -f "$run/upper/out/done.log"; exit; fi
# With trace.py in the class: the median time of each step, in ms, by document
# and mode. The clock is the processor's cycle counter.
khz=$(awk -F: '/cpu MHz/ { printf "%d", $2 * 1000; exit }' /proc/cpuinfo)
python3 -I research/compositor-comparison/steps.py "$run/serial.log" "$khz" "$@" | tee -a "$run/results.txt"
test -f "$run/upper/out/done.log"
