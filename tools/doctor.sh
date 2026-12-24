#!/bin/sh
# Report what can be built on this machine. Changes nothing.
cd "$(dirname "$0")/.." || exit 1
missing=0
have() { # have LABEL COMMAND...
	label=$1; shift
	if "$@" > /dev/null 2>&1; then echo "  ok       $label"; else echo "  MISSING  $label"; missing=1; fi
}
result() { if [ $missing = 0 ]; then echo "  => ready"; else echo "  => not ready"; fi; }

echo "make test - the portable core on Linux"
have "C compiler (cc)" command -v cc
have "Python 3 (python3)" command -v python3
have "patch" command -v patch
result; core=$missing

echo; echo "make datatype PROFILE=native - the class for AROS"
have "an AROS chosen by: make setup AROS_BUILD=dir" test -d build/pair
have "its compiler" sh -c 'build/pair/bin/*-aros-gcc --version'
have "its headers and libraries" test -f build/pair/guest/Developer/lib/libautoinit.a
have "genmodule and createdtdesc" test -x build/pair/tools/genmodule -a -x build/pair/tools/createdtdesc
[ $core = 0 ] || missing=1
result; native=$missing

echo; echo "make datatype PROFILE=cairo or bidi - also needs"
have "its C++ compiler" sh -c 'build/pair/bin/*-aros-g++ --version'
have "its static FreeType" test -f build/pair/guest/Developer/lib/libfreetype2.static.a
have "ninja" command -v ninja
have "pkg-config" command -v pkg-config
have "curl" command -v curl
have "flock" command -v flock
[ $native = 0 ] || missing=1
result

echo; echo "Help: docs/build.md"
exit $core
