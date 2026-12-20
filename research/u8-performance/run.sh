#!/bin/sh
# U8 against the commit before it: the same guest, documents and window, one
# boot at a time, the versions alternating. Run alone: it measures time.
# usage: research/u8-performance/run.sh [BOOTS]   (after a BUILD_ONLY rich.sh)
#   BASE=96c265e   the version compared with the working tree
set -eu
cd "$(dirname "$0")/../.."
root=$PWD boots=${1:-3} base=${BASE:-96c265e}
pair=$(realpath -e "$HOME/aros-sdk/hosted-x86_64/current")
out=$root/build/u8-performance; rm -rf "$out"; mkdir -p "$out"
"$HOME/aros-sdk/tools/disk-check.sh" "$root/build"

# The earlier class, from its own copy of the tree; the shared ports and deps are read only.
git archive "$base" | (mkdir -p "$out/old" && tar x -C "$out/old")
mkdir -p "$out/old/build"; ln -s "$root/build/deps" "$root/build/ports" "$out/old/build/"
(cd "$out/old" && make -s -j4 -f native/Makefile PROFILE=bidi PAIR="$pair" BUILD=build/aros) > "$out/old.log" 2>&1
python3 tests/aros/module_libraries.py "$out/old/build/aros/bidi/markdown/markdown.datatype" "$pair/guest" > /dev/null

inputs() { # VERSION DIR
	i=$2/inputs; mkdir -p "$i/C" "$i/S" "$i/out" "$i/Classes/DataTypes" "$i/vera" "$2/upper" "$2/ovl-work" "$2/merged"
	cp build/aros/bidi/dtview "$i/C/"
	cp build/aros/bidi/markdown/Markdown "$i/"
	cp "$1" "$i/Classes/DataTypes/markdown.datatype"
	for f in VeraSans VeraSansBold VeraSansItalic VeraSansBoldItalic VeraMono; do cp "$pair/guest/Fonts/TrueType/$f.ttf" "$i/vera/"; done
	python3 tests/aros/viewing.py rich "$i" > /dev/null
	# the same document with only what Vera has
	python3 -I -c 'import sys; t=open(sys.argv[1],encoding="utf-8").read(); open(sys.argv[2],"w",encoding="utf-8").write("".join(c for c in t if ord(c)<0x180))' "$i/rich.md" "$i/latin.md"
	{ echo 'FailAt 21'; echo 'Stack 262144'; echo 'Copy SYS:Markdown DEVS:DataTypes/'; echo 'AddDataTypes REFRESH >NIL:'
	  echo 'C:dtview perf x >SYS:out/perf.txt'; echo 'Shutdown'; } > "$i/S/amdt-run"
	printf 'Run >NIL: Execute S:amdt-run\n' > "$i/S/User-Startup"
	: > "$2/manifest.txt"
}
n=0
while [ $n -lt "$boots" ]; do
	n=$((n + 1))
	for v in old new; do
		[ $v = old ] && class=$out/old/build/aros/bidi/markdown/markdown.datatype || class=build/aros/bidi/markdown/markdown.datatype
		r=$out/$v-$n; inputs "$class" "$r"
		tests/aros/guest.sh "$r" "$pair" 180
		sed "s/^/$v $n /" "$r/upper/out/perf.txt" >> "$out/perf.txt"
		rm -rf "$r/merged" "$r/ovl-work"
	done
done
python3 -I - "$out/perf.txt" <<'P'
import re, statistics, sys
v = {}
for line in open(sys.argv[1]):
    version, boot, _, what, *pairs = line.split()
    for k, x in (p.split("=") for p in pairs):
        if k != "rich": v.setdefault((what, k), {}).setdefault(version, []).append(float(x))
print(f"{'measure':34} {'before':>12} {'U8':>12} {'change':>9}")
for (what, k), d in v.items():
    a, b = statistics.median(d.get("old", [0])), statistics.median(d.get("new", [0]))
    print(f"{what + ' ' + k:34} {a:12.1f} {b:12.1f} {(b - a) / a * 100 if a else 0:+8.1f}%")
P
