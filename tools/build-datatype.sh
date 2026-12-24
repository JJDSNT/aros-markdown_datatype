#!/bin/sh
# Build the class of one profile for the AROS chosen by `make setup`, with
# everything it needs, into build/datatype/<cpu>-<profile>.
# usage: tools/build-datatype.sh native|cairo|bidi
set -eu
unset MAKEFLAGS MFLAGS MAKELEVEL
cd "$(dirname "$0")/.."
profile=${1:-bidi}
case $profile in native|cairo|bidi) ;; *) echo "PROFILE is native, cairo or bidi, not '$profile'" >&2; exit 2 ;; esac
pair=$PWD/build/pair
[ -d "$pair" ] || { echo "Choose your AROS first: make setup AROS_BUILD=dir" >&2; exit 1; }
cpu=$(basename "$pair"/bin/*-aros-gcc); cpu=${cpu%-aros-gcc}
jobs=${JOBS:-$(getconf _NPROCESSORS_ONLN)}
work=build/datatype/$cpu
export JOBS="$jobs"

make -s deps
if [ "$profile" != native ]; then
	case $cpu in x86_64|m68k) ;; *) echo "cairo and bidi are built for x86_64 and m68k only; for $cpu use PROFILE=native" >&2; exit 1 ;; esac
	make -s unicode-deps bidi-deps
	side=aros; [ $cpu = x86_64 ] || side=aros-$cpu
	# Only the first time takes minutes: later nothing is older than its source.
	PAIR=$pair PORTS_OUT=$PWD/$work/ports PORTS_TESTS=0 native/ports/build.sh $side
fi
# The compilers of AROS for m68k warn about registers that its own headers name.
defs=; [ $cpu != m68k ] || defs=-Wno-volatile-register-var
make -j"$jobs" -f native/Makefile PROFILE="$profile" PAIR="$pair" BUILD="$work" \
	PORTS="$PWD/$work/ports" RENDER="$work/render-$profile" MODULE_DEFS="$defs"

out=build/datatype/$cpu-$profile
rm -rf "$out"
mkdir -p "$out/Classes/DataTypes" "$out/Devs/DataTypes" "$out/Licenses"
cp "$work/$profile/markdown/markdown.datatype" "$out/Classes/DataTypes/"
cp "$work/$profile/markdown/Markdown" "$out/Devs/DataTypes/"
cp LICENSE THIRD-PARTY-NOTICES.md licenses/*.txt "$out/Licenses/"
echo
echo "Built for $cpu, profile $profile:"
echo "  $out/Classes/DataTypes/markdown.datatype"
echo "  $out/Devs/DataTypes/Markdown"
echo "Next: make install PROFILE=$profile DEST=/path/to/AROS, or copy both to SYS: and run AddDataTypes REFRESH"
