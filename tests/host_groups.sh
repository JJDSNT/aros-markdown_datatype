#!/bin/sh
# Run every test program of the renderer that a build has, all at once.
# usage: tests/host_groups.sh BUILD OUTDIR   (after native/ports/tests.sh host)
set -u; cd "$(dirname "$0")/.."
B=$1; O=$2; rm -rf "$O"; mkdir -p "$O"; F=build/ports/fonts
CJK=$F/NotoSansCJK-Regular.ttc; IND=$F/NotoSansDevanagari-Regular.ttf; EMO=$F/NotoColorEmoji.ttf
SB=build/deps/sheenbidi-3.0.0/Tools/Unicode; SO=build/deps/sheenbidi/Tools/Unicode; UB=build/deps/unibreak-8.0.1; U6=build/deps/unibreak; UC=build/deps/ucd-15.1
g() { n=$1; shift; [ -x "$1" ] || return 0; { "$@" > "$O/$n.txt" 2>&1; echo $? > "$O/$n.rc"; } & }
g hb $B/test-hb $F/DejaVuSans.ttf $F/DejaVuSans-Bold.ttf $CJK $IND $EMO
g cairo $B/test-cairo $F $CJK $IND
g cairo-unicode $B/test-cairo-unicode $F $CJK $IND
g unicode17 $B/test-unicode $UB/GraphemeBreakTest.txt --candidate-17
g unicode15 $B/test-unicode $U6/GraphemeBreakTest.txt --candidate-15.1
g display-unicode $B/test-display-unicode
g itemize $B/test-itemize
g linebreak15 $B/test-linebreak $UC/LineBreakTest.txt tests/linebreak-8.0.1-15.1-known.txt --candidate-15.1
g linebreak17 $B/test-linebreak $UB/LineBreakTest.txt tests/linebreak-8.0.1-17-known.txt --candidate-17
g bidi $B/test-bidi $SB/BidiCharacterTest.txt
g bidi15 $B/test-bidi $SO/BidiCharacterTest.txt
g bidi-classes $B/test-bidi --classes $SB/BidiTest.txt
g bidi-classes15 $B/test-bidi --classes $UC/BidiTest.txt
g bidi-properties $B/test-bidi-properties $SB/DerivedBidiClass.txt $SO/DerivedBidiClass.txt
g bidi-alloc $B/test-bidi-alloc
g shape $B/test-bidi-shape $F $CJK $O/line.png
g wrap $B/test-bidi-wrap $F $CJK $O/wrap.png
g geometry $B/test-bidi-geometry $F $CJK $O/selection.png
g page $B/test-bidi-page $F $O/page.png
g literal $B/test-bidi-literal $F $O/literal.png $O/unicode-literal.png $CJK
g viewer $B/test-bidi-viewer $F $O/viewer.png
g memory $B/test-render-memory $F tests/fixtures/render.md
g growth $B/test-growth $F
g ltr $B/test-ltr $F $SB/DerivedBidiClass.txt
wait
rc=0 n=0
for f in "$O"/*.rc; do
	n=$((n+1)); read -r r < "$f"
	[ "$r" = 0 ] || { rc=1; echo "FAIL $(basename "$f" .rc)"; tail -3 "${f%.rc}.txt"; }
done
[ $n -gt 0 ] || { echo "no test program in $B"; rc=1; }
echo "$n groups run"; exit $rc
