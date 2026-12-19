#!/bin/sh
# The pictures of every document on AROS must be those of the host, for one
# profile. usage: tests/aros/pictures.sh cairo|bidi   (after native/ports/tests.sh for both sides)
set -eu
cd "$(dirname "$0")/../.."
profile=$1; suffix=; [ "$profile" = bidi ] || suffix=-$profile
pair=$(realpath -e "$HOME/aros-sdk/hosted-x86_64/current")
run=$PWD/build/aros-pictures-$profile; rm -rf "$run"
mkdir -p "$run/inputs/C" "$run/inputs/S" "$run/inputs/out" "$run/upper/data" "$run/ovl-work" "$run/merged"
"$pair/bin/x86_64-aros-strip" --strip-unneeded -o "$run/inputs/C/page-hash" build/render-aros$suffix/page-hash
cp -r build/ports/fonts "$run/upper/fonts"
cp README.md docs/*.md tests/fixtures/*.md "$run/upper/data/"
{
	echo 'FailAt 100'; echo 'Stack 1048576'
	for f in "$run"/upper/data/*.md; do echo "C:page-hash >>SYS:out/hash.txt SYS:fonts SYS:data/$(basename "$f")"; done
	echo 'Echo done >SYS:out/done.log'; echo 'Shutdown'
} > "$run/inputs/S/hash-run"
printf 'Run >NIL: Execute S:hash-run\n' > "$run/inputs/S/User-Startup"
tests/aros/guest.sh "$run" "$pair" "${AROS_RUN_TIMEOUT:-400}"
test -f "$run/upper/out/done.log" || { echo "guest did not finish; see $run/serial.log" >&2; exit 1; }
build/render-host$suffix/page-hash build/ports/fonts "$run"/upper/data/*.md > "$run/host.txt"
diff "$run/host.txt" "$run/upper/out/hash.txt"
echo "$(wc -l < "$run/host.txt") documents give the same pictures"
