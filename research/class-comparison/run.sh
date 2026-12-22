#!/bin/sh
# Two Markdown classes with the same descriptor, documents, window and guest,
# so that a difference has one cause: the descriptor, the class, its text or
# its drawing. Each class runs with DTF_ASCII and with DTF_BINARY.
#
# usage: research/class-comparison/run.sh OTHER.datatype [OTHER-BINARY.datatype]
#   OTHER is md4a.datatype, built from its pull request (not kept here). The
#   second is a build for the test only, with the check of DTF_ASCII in its
#   loader taken out; without it the first is used for both.
#   After tests/aros/run.sh, whose build of our class and tools is used.
set -eu
cd "$(dirname "$0")/../.."
ascii=$(realpath -e "$1"); binary=$(realpath -e "${2:-$1}")
pair=$(realpath -e "$HOME/aros-sdk/hosted-x86_64/current")
tool=${AROS_TOOLS:-$HOME/aros-build-sdk-d02e9b6-claude/bin/linux-x86_64/tools}/createdtdesc
here=research/class-comparison work=$PWD/build/class-comparison
"$HOME/aros-sdk/tools/disk-check.sh" "$PWD/build"
rm -rf "$work"; mkdir -p "$work"
"$pair/bin/x86_64-aros-gcc" -O2 -Wall -Wextra -Wno-pointer-sign -Werror $here/save.c -o "$work/save"

guest() { # FLAG NAME BASE MODULE
	r=$work/$3-$1
	mkdir -p "$r/inputs/C" "$r/inputs/S" "$r/inputs/out" "$r/inputs/new" "$r/inputs/Classes/DataTypes" \
		"$r/upper" "$r/ovl-work" "$r/merged"
	printf '# test\nName=%s\nVersion=$VER: %s 1.0 (20.12.2026)\nBaseName=%s\nPattern=#?.(md|markdown)\nGroupID=text\nID=mdwn\nFlags=DTF_%s\nPriority=3\n' \
		"$2" "$2" "$3" "$1" > "$r/inputs/new/d.dtd"
	(cd "$r/inputs/new" && "$tool" d.dtd)
	cp "$work/save" build/aros/bidi/dtview "$r/inputs/C/"
	cp $here/*.md "$r/inputs/"; cp "$4" "$r/inputs/Classes/DataTypes/$3.datatype"
	{
		echo 'FailAt 100'; echo 'Stack 262144'
		echo "Copy SYS:new/$2 DEVS:DataTypes/"; echo 'AddDataTypes REFRESH >NIL:'
		for d in latin mixed world; do
			echo "C:save >SYS:out/$d.log SYS:$d.md $d"; echo "Copy CLIPS: SYS:out/clip-$d ALL QUIET"
		done
		for d in latin mixed world; do
			echo "Run >NIL: SYS:Utilities/MultiView SYS:$d.md"
			echo "C:dtview window $d.md"; echo 'Wait 1'; echo "C:dtview shot $d"
		done
		echo Shutdown
	} > "$r/inputs/S/compare"
	printf 'Run >NIL: Execute S:compare\n' > "$r/inputs/S/User-Startup"
	tests/aros/guest.sh "$r" "$pair" 150
}
guest ASCII MD4A md4a "$ascii" & guest BINARY MD4A md4a "$binary" &
guest ASCII Markdown markdown build/aros/bidi/markdown/markdown.datatype &
guest BINARY Markdown markdown build/aros/bidi/markdown/markdown.datatype &
wait
for r in "$work"/*-ASCII "$work"/*-BINARY; do
	echo "== $(basename "$r")"; cat "$r"/upper/out/*.log
	for d in latin mixed world; do
		f=$r/upper/out/clip-$d/0
		[ ! -f "$f" ] || echo "$d copied: $(strings -n 4 "$f" | grep -c '^.*CHRS') CHRS, $(grep -ac UTF8 "$f") UTF8, $(wc -c < "$f") bytes"
	done
done
echo "pictures: $work/*/*.png"
