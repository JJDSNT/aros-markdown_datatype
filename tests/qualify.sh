#!/bin/sh
# The qualification matrix of the three profiles. Steps that do not depend on
# each other run together; what measures time runs last and alone.
# usage: tests/qualify.sh      (after `make deps`, native/ports/build.sh host and aros)
#   result: build/qualification/results.txt, with a log for each step
#   MEASURE=0    without the steps that measure time
set -u
cd "$(dirname "$0")/.."
q=build/qualification; rm -rf $q; mkdir -p $q
"$HOME/aros-sdk/tools/disk-check.sh" "$PWD/build" || exit 1
pair=$(realpath -e "$HOME/aros-sdk/hosted-x86_64/current"); cc=$pair/bin/x86_64-aros-gcc

# step PROFILE PLATFORM NAME COMMAND...: one line of the matrix
step() {
	p=$1 o=$2 n=$3; shift 3; log=$q/$p.$o.$n.log
	if "$@" > "$log" 2>&1; then r=PASS; else r=FAIL; fi
	printf '%-7s %-7s %-13s %-22s %s\n' $r "$p" "$o" "$n" "$(grep -v '^ *$' "$log" | tail -1 | cut -c1-90)" >> $q/results.txt
}
pending() { printf 'PENDING %-7s %-13s %-22s %s\n' "$1" "$2" "$3" "$4" >> $q/results.txt; }

same_pictures() { # documents without right-to-left text look the same in both profiles
	build/render-host/page-hash build/ports/fonts README.md docs/*.md tests/fixtures/*.md > $q/bidi.hash &&
	build/render-host-cairo/page-hash build/ports/fonts README.md docs/*.md tests/fixtures/*.md > $q/cairo.hash || return 1
	python3 -I - $q/bidi.hash $q/cairo.hash README.md docs/*.md tests/fixtures/*.md <<'P'
import sys, unicodedata
a, b = (open(f).read().splitlines() for f in sys.argv[1:3]); same = wrong = other = 0
assert len(a) == len(b) == len(sys.argv) - 3
for x, y, f in zip(a, b, sys.argv[3:]):
    rtl = any(unicodedata.bidirectional(c) in ("R", "AL") for c in open(f, encoding="utf-8").read())
    if x == y: same += 1
    elif rtl: other += 1
    else: wrong += 1; print("differs:", x, "|", y)
print(f"{same} equal, {other} with right-to-left text differ, {wrong} wrong"); sys.exit(wrong != 0)
P
}
compiled_i386() { # only compiled: there is no i386 system image here
	inc="-Iinclude -Inative -Ibuild/aros/$1/markdown -Ibuild/deps/md4c -Ibuild/deps/unibreak-8.0.1"
	case $1 in
	native) files="amdt amdt_layout amdt_selection amdt_display amdt_action amdt_syntax amdt_textrows amdt_pool amdt_viewer amdt_plain amdt_picture"; own="markdownclass clip link search document picture memory gfxview"; def= ;;
	*) files=$(cd src && ls *.c | sed 's/\.c$//'); own="markdownclass clip link search document picture memory view libc"; def="-DAMDT_WITH_BIDI_SHAPING=1"
		inc="$inc -Ibuild/deps/sheenbidi-3.0.0/Headers/SheenBidi -Ibuild/deps/sheenbidi-3.0.0/Headers $(PKG_CONFIG_LIBDIR=build/ports/aros/lib/pkgconfig pkg-config --cflags harfbuzz cairo freetype2)"
		[ "$1" = bidi ] || def="$def -DAMDT_WITHOUT_BIDI=1" ;;
	esac
	d=$q/i386-$1; mkdir -p $d; rc=0
	for f in $files; do $cc -m32 -std=c99 -O2 -Wall -Wextra -Werror -DMD4C_USE_UTF8 $inc $def -c src/$f.c -o $d/$f.o || rc=1; done
	for f in $own; do $cc -m32 -std=gnu11 -O2 -Wall -Wextra -Werror -Wno-unused-parameter -Wno-pointer-sign -fno-builtin $inc $def -c native/$f.c -o $d/$f.o || rc=1; done
	size $d/*.o | awk 'NR>1 { t += $1 + $2 } END { print "our code: " t " bytes" }'; return $rc
}
sizes() {
	"$pair/bin/x86_64-aros-size" build/aros/$1/markdown/markdown.datatype | awk 'NR == 2 { printf "code %d, data %d, bss %d; ", $1, $2, $3 }'
	python3 tests/aros/module_libraries.py build/aros/$1/markdown/markdown.datatype "$pair/guest" > $q/$1.libraries || { cat $q/$1.libraries; return 1; }
	sed -n '1s/.*opens: //p' $q/$1.libraries
}
aros_builds() ( # one after the other: they share objects
	native/ports/tests.sh aros && native/ports/tests.sh aros cairo || return 1
	for p in native cairo bidi; do PROFILE=$p BUILD_ONLY=1 tests/aros/run.sh || return 1; done
	for p in cairo bidi; do PROFILE=$p BUILD_ONLY=1 tests/aros/rich.sh || return 1; done
	BUILD_ONLY=1 tests/aros/drawn.sh || return 1
	BUILD_ONLY=1 tests/aros/links.sh || return 1
	BUILD_ONLY=1 tests/aros/answers.sh || return 1
	BUILD_ONLY=1 tests/aros/search.sh || return 1
	BUILD_ONLY=1 tests/aros/documents.sh || return 1
	BUILD_ONLY=1 tests/aros/local.sh || return 1
	echo built
)

# Builds, and the tests of the core
export JOBS=3
step all host core make test &
step all host core-sanitized make sanitize &
step bidi host build native/ports/tests.sh host &
step cairo host build native/ports/tests.sh host cairo &
(SANITIZE=1; export SANITIZE; step bidi host build-sanitized native/ports/tests.sh host; step cairo host build-sanitized native/ports/tests.sh host cairo) &
wait
# it also uses the host builds
step all hosted-x86_64 build aros_builds

# The renderer on the host
step bidi host groups tests/host_groups.sh build/render-host $q/groups-bidi &
step cairo host groups tests/host_groups.sh build/render-host-cairo $q/groups-cairo &
step bidi host groups-sanitized tests/host_groups.sh build/render-host-san $q/groups-bidi-san &
step cairo host groups-sanitized tests/host_groups.sh build/render-host-cairo-san $q/groups-cairo-san &
step both host same-pictures same_pictures &
wait
# The class and the pictures on AROS; each guest has its own files and display
for p in native cairo bidi; do step $p i386 compiled-only compiled_i386 $p; step $p hosted-x86_64 size-and-libraries sizes $p; done &
for p in native cairo bidi; do (PROFILE=$p; export PROFILE; step $p hosted-x86_64 text-class tests/aros/run.sh) & done
step native hosted-x86_64 view tests/aros/drawn.sh &
step all hosted-x86_64 web-links tests/aros/links.sh &
step all hosted-x86_64 answers tests/aros/answers.sh &
step all hosted-x86_64 search tests/aros/search.sh &
step all hosted-x86_64 documents tests/aros/documents.sh &
step all hosted-x86_64 local-pictures tests/aros/local.sh &
step bidi hosted-x86_64 unicode-and-renderer native/ports/run.sh render &
step cairo hosted-x86_64 unicode-and-marks env PORTS_RUN=cairo native/ports/run.sh cairo &
for p in cairo bidi; do step $p hosted-x86_64 pictures-as-host tests/aros/pictures.sh $p & done
wait
if [ "${MEASURE:-1}" = 1 ]; then
	step bidi host cancel-latency build/render-host/cancel-latency build/ports/fonts 256 16 100
	step cairo host cancel-latency build/render-host-cairo/cancel-latency build/ports/fonts 256 16 100
	step bidi hosted-x86_64 cancel-latency native/ports/run.sh latency
	for p in cairo bidi; do (PROFILE=$p; export PROFILE; step $p hosted-x86_64 rich-class tests/aros/rich.sh); done
	for p in native cairo bidi; do
		step $p hosted-x86_64 costs research/compositor-comparison/class.sh $p build/aros/$p/markdown tests/fixtures/render.md docs/portable-bidi-wrap.md build/aros-rich-bidi/inputs/big.md
	done
else pending all hosted-x86_64 time-and-faults "MEASURE=0"; fi
for p in native cairo bidi; do
	pending $p i386 run "no system image"
	pending $p m68k build-and-run "no toolchain of central quality here"
	pending $p big-endian run "comes with m68k"
	pending $p SMP run "blocked by the copy process life cycle, see docs/native-next.md"
done
sort -k2,2 -k3,3 -k4,4 -o $q/results.txt $q/results.txt
cat $q/results.txt
! grep -q '^FAIL' $q/results.txt
