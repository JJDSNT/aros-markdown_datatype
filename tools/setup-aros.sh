#!/bin/sh
# Select the AROS to build for, once: links in build/pair. That AROS is only read.
#   AROS_BUILD   directory where AROS's configure was run, after a complete make;
# or all of:
#   AROS_CC      its <cpu>-aros-gcc
#   AROS_SDK     its .../AROS/Developer
#   AROS_TOOLS   the directory with its host tools genmodule and createdtdesc
set -eu
cd "$(dirname "$0")/.."
fail() { echo "setup: $1" >&2; exit 1; }

[ -n "${AROS_BUILD:-}${AROS_CC:-}${AROS_SDK:-}${AROS_TOOLS:-}" ] || {
	echo "usage: make setup AROS_BUILD=dir" >&2
	echo "       make setup AROS_CC=.../x86_64-aros-gcc AROS_SDK=.../AROS/Developer AROS_TOOLS=.../tools" >&2
	exit 2
}
if [ -n "${AROS_BUILD:-}" ]; then
	[ -f "$AROS_BUILD/config/make.cfg" ] || fail "$AROS_BUILD/config/make.cfg is missing; is this where configure was run?"
	set -- "$AROS_BUILD"/bin/*/AROS/Developer
	[ $# = 1 ] || [ -n "${AROS_SDK:-}" ] || fail "several targets in $AROS_BUILD/bin; add AROS_SDK=.../AROS/Developer"
	AROS_SDK=${AROS_SDK:-$1}
	AROS_TOOLS=${AROS_TOOLS:-${AROS_SDK%/AROS/Developer}/tools}
	if [ -z "${AROS_CC:-}" ]; then
		# configure records where the cross compiler is. The directory is named <platform>-<cpu>.
		cross=$(sed -n 's/^CROSSTOOLSDIR[[:space:]]*:=[[:space:]]*//p' "$AROS_BUILD/config/make.cfg" | head -n 1)
		target=${AROS_SDK%/AROS/Developer}
		AROS_CC=$cross/${target##*-}-aros-gcc
	fi
fi
[ -d "${AROS_SDK:-}/include" ] || fail "AROS_SDK '${AROS_SDK:-}' is not the Developer directory of an AROS"
[ -f "$AROS_SDK/lib/libautoinit.a" ] || fail "$AROS_SDK/lib/libautoinit.a is missing; is that build complete?"
found=$(command -v "${AROS_CC:-}") || fail "compiler '${AROS_CC:-}' not found; pass AROS_CC"
for t in genmodule createdtdesc; do
	[ -x "${AROS_TOOLS:-}/$t" ] || fail "'${AROS_TOOLS:-}/$t' not found; pass AROS_TOOLS"
done
cross=$(cd "$(dirname "$found")" && pwd)
cpu=$(basename "$found"); cpu=${cpu%-aros-gcc}
guest=$(cd "$AROS_SDK/.." && pwd); host_tools=$(cd "$AROS_TOOLS" && pwd)
for t in ar strip; do [ -x "$cross/$cpu-aros-$t" ] || fail "$cross/$cpu-aros-$t is missing"; done

# Both are generated here; objects belong to the AROS they were built for.
rm -rf build/pair build/datatype
mkdir -p build/pair/bin
ln -s "$guest" build/pair/guest
ln -s "$host_tools" build/pair/tools
for t in ar strip ranlib; do ln -s "$cross/$cpu-aros-$t" "build/pair/bin/$cpu-aros-$t"; done
for t in gcc g++; do
	printf '#!/bin/sh\nexec "%s" --sysroot="%s" "$@"\n' "$cross/$cpu-aros-$t" "$guest/Developer" > "build/pair/bin/$cpu-aros-$t"
	chmod +x "build/pair/bin/$cpu-aros-$t"
done
echo "AROS:      $guest ($cpu)"
echo "Compiler:  $cross"
echo "Ready. Next: make datatype PROFILE=native, or make datatype for the rich view"
