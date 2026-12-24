#!/bin/sh
# X1 (docs/upstream-contributions.md): text.datatype with the patches of
# upstream/text-marked-text and its test, developer/debug/test/datatypeslib/textmarked.c, built with a central
# pair and run in a guest: the text.datatype of the image with OLD, then the new.
#
# usage: research/marked-text/run.sh m68k|x86_64 [WORKTREE]
#   WORKTREE  sources of AROS to take instead of the patches of this repository
#   TEST  another source of the test, to look into a failure
#   SETTLE  seconds for the desktop to finish opening (default 5)
#   EMU  the unpacked Amiberry, for m68k. An emulator is not an Amiga: what it
#        shows of byte order, of 32 bits and of the logic holds; times do not.
set -eu
cd "$(dirname "$0")/../.."
root=$PWD; cpu=$1; tree=${2:+$(realpath -e "$2")}
case $cpu in
m68k) target=amiga-m68k ;;
x86_64) target=hosted-x86_64 ;;
*) exit 2 ;;
esac
pair=$(realpath -e "$HOME/aros-sdk/$target/current"); image=$pair/guest
tools=${AROS_TOOLS:-$PWD/build/pair/tools}
cc="$pair/bin/$cpu-aros-gcc"; out=$root/build/x1/$cpu${NAME:-}; obj=$out/obj
quiet=; [ $cpu != m68k ] || quiet=-Wno-volatile-register-var # the AROS call macros
emu=${EMU:-$HOME/emu/amiberry-dl/squashfs-root}
"$HOME/aros-sdk/tools/disk-check.sh" "$root/build"
rm -rf "$out"; mkdir -p "$obj/include/datatypes"
if [ -n "$tree" ]; then made=$(git -C "$tree" log -1 --format=%H; git -C "$tree" status --short)
else
	made=$(python3 upstream/series.py tree text-marked-text); tree=$out/aros; mkdir "$tree"
	git -C "${AROS_REPO:-$HOME/AROS}" archive -o "$out/aros.tar" "$made" workbench/classes/datatypes/text workbench/classes/datatypes/dtio64.h \
		compiler/include/datatypes/textclass.h developer/debug/test/datatypeslib
	tar -xf "$out/aros.tar" -C "$tree"; rm "$out/aros.tar"
fi

src=$tree/workbench/classes/datatypes/text
cp "$tree/compiler/include/datatypes/textclass.h" "$obj/include/datatypes/"
"$tools/genmodule" -c "$src/text.conf" -d "$obj" writelibdefs text datatype
"$tools/genmodule" -c "$src/text.conf" -d "$obj" writefiles text datatype
flags="-O2 -g -Wall -Wno-pointer-sign $quiet -I$obj/include -I$obj -I$src -DCOMPILE_DATATYPE -DMORPHOS_AG_EXTENSION"
for f in textclass support agextension; do
	"$cc" $flags -c "$src/$f.c" -o "$obj/$f.o" 2> "$obj/$f.log" || { cat "$obj/$f.log"; exit 1; }
done
for f in start end; do "$cc" $flags -Wno-unused -include text_libdefs.h -c "$obj/text_$f.c" -o "$obj/$f.o"; done
"$cc" -nostartfiles -static "$obj/start.o" "$obj/textclass.o" "$obj/support.o" "$obj/agextension.o" "$obj/end.o" -o "$out/text.datatype"
"$cc" -O2 -Wall -Wextra -Wno-pointer-sign $quiet -Wno-unused-parameter -Werror -I"$obj/include" \
	"${TEST:-$tree/developer/debug/test/datatypeslib/textmarked.c}" -o "$out/textmarked"
"$pair/bin/$cpu-aros-strip" --strip-unneeded "$out/text.datatype"
[ "${BUILD_ONLY:-0}" = 0 ] || exit 0

guest() {
	run=$out/$1; what=$2
	mkdir -p "$run/inputs/C" "$run/inputs/S" "$run/inputs/out" "$run/upper" "$run/ovl-work" "$run/merged" "$run/home"
	mkdir -m 700 "$run/xdg"
	cp "$out/textmarked" "$run/inputs/C/"
	[ -n "$what" ] || { mkdir -p "$run/inputs/Classes/DataTypes"; cp "$out/text.datatype" "$run/inputs/Classes/DataTypes/"; }
	{
		printf 'FailAt 21\nStack 262144\nWait %s\n' "${SETTLE:-5}"
		echo "C:textmarked >SYS:out/result.txt $what"
		echo 'Echo "rc $RC" >SYS:out/rc.txt'
		echo 'Echo done >SYS:out/done.log'
		[ $cpu = m68k ] || echo Shutdown
	} > "$run/inputs/S/x1-run"
	printf 'Run >NIL: Execute S:x1-run\n' > "$run/inputs/S/User-Startup"
	{ echo "pair=$pair"; echo "tree=$made"
	  (cd "$run/inputs" && find . -type f -exec sha256sum {} + | sort -k2); } > "$run/manifest.txt"
	if [ $cpu = x86_64 ]; then "$root/tests/aros/guest.sh" "$run" "$pair" 200
	else
		unshare --user --map-current-user --keep-caps --mount --pid --fork --net --kill-child sh -eu -c '
			run=$1; image=$2; emu=$3
			mount -t overlay overlay -o "lowerdir=$run/inputs:$image,upperdir=$run/upper,workdir=$run/ovl-work" "$run/merged"
			ip link set lo up
			Xvfb -displayfd 3 3> "$run/display" -screen 0 800x600x24 -nolisten unix -listen tcp -ac > "$run/xvfb.log" 2>&1 &
			i=0; while [ ! -s "$run/display" ] && [ $i -lt 100 ]; do sleep 0.1; i=$((i + 1)); done
			export DISPLAY=127.0.0.1:$(cat "$run/display") XDG_RUNTIME_DIR=$run/xdg SDL_VIDEODRIVER=x11 HOME=$run/home
			unset WAYLAND_DISPLAY
			"$emu/AppRun" --log -G -r "$image/boot/amiga/aros-rom.bin" -K "$image/boot/amiga/aros-ext.bin" --model A3000 \
				-s cpu_type=68030 -s cpu_model=68030 -s fpu_model=0 -s cpu_speed=max -s cpu_compatible=false -s chipmem_size=4 \
				-s z3mem_size=64 -s sound_output=none \
				-s "filesystem2=rw,DH0:System:$run/merged,10" > "$run/amiberry.log" 2>&1 &
			i=0; while [ ! -s "$run/upper/out/done.log" ] && [ $i -lt 600 ]; do sleep 0.5; i=$((i + 1)); done
			sleep 1; import -window root "$run/screen.png" || true
		' sh "$run" "$image" "$emu" || true
		chmod -R u+rwx "$run/ovl-work" 2>/dev/null || true
		rm -rf "$run/ovl-work" "$run/merged" "$run/home" "$run/xdg"
	fi
	echo "== $cpu, $1"; cat "$run/upper/out/result.txt" "$run/upper/out/rc.txt" &&
		grep -q '^rc 0' "$run/upper/out/rc.txt"
}
rc=0
guest image OLD > "$out/image.txt" 2>&1 & old=$!
guest new '' > "$out/new.txt" 2>&1 & new=$!
wait $old || rc=1
wait $new || rc=1
cat "$out/image.txt" "$out/new.txt"
exit $rc
