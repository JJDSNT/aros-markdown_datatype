#!/bin/sh
# Run the Pixman tests and the renderer tests on the host and on hosted AROS
# and compare them: exit code, printed checksums and decoded pixels.
# Build first: native/ports/build.sh and native/ports/tests.sh, for host and aros.
#
# usage: native/ports/run.sh [GROUP...]     (px1 px2 px3 px4 render cairo native; default all; unlocked and latency on request)
#   PORTS_TIMEOUT   seconds before a guest is killed (default 900)
set -eu
cd "$(dirname "$0")/../.."
root=$PWD; work=$root/build/ports-run${PORTS_RUN:+-$PORTS_RUN} # a name of its own to run beside another
pair=$(realpath -e "$HOME/aros-sdk/hosted-x86_64/current")
groups=${*:-px1 px2 px3 px4 render cairo native}
"$HOME/aros-sdk/tools/disk-check.sh" "$root/build"
mkdir -p "$work"

# The long Pixman tests go to guests of their own; the guests run in parallel.
{
	grep -v '^#' native/ports/render-tests.txt
	while read -r t; do
		case $t in tolerance-test) g=px1 ;; composite) g=px2 ;; scaling-test|affine-test) g=px3 ;; *) g=px4 ;; esac
		echo "$g px-$t | px-$t"
	done < native/ports/pixman-tests.txt
} > "$work/list"

data=$work/data; rm -rf "$data"; mkdir -p "$data"
deps=build/deps
cp tests/fixtures/render.md $deps/unibreak-8.0.1/GraphemeBreakTest.txt $deps/unibreak-8.0.1/LineBreakTest.txt "$data/"
cp tests/linebreak-8.0.1-17-known.txt "$data/linebreak-known.txt"
for f in BidiCharacterTest BidiTest DerivedBidiClass; do cp "$deps/sheenbidi-3.0.0/Tools/Unicode/$f.txt" "$data/"; done
cp $deps/sheenbidi/Tools/Unicode/DerivedBidiClass.txt "$data/DerivedBidiClass-2.7.txt"

program() { case $3:$2 in *:px-*) echo "build/ports/$1/bin/$2" ;; cairo:*) echo "build/render-$1-cairo/$2" ;; *) echo "build/render-$1/$2" ;; esac; }
place() { echo "$1" | sed "s#FONTS#$2#g;s#OUT/#$3/#g;s#DATA#$4#g"; }

host_group() {
	out=$work/host-$1; mkdir -p "$out"
	case $1 in native|unlocked|latency) return 0 ;; esac # AROS only
	grep "^$1 " "$work/list" | while read -r g name bar prog args; do
		p=$(program host "$prog" "$1")
		# an unchanged host program keeps its result
		if [ "$out/$name.rc" -nt "$p" ] && [ "$out/$name.rc" -nt native/ports/render-tests.txt ]; then continue; fi
		rc=0; "$p" $(place "$args" build/ports/fonts "$out" "$data") > "$out/$name.txt" 2> "$out/$name.err" || rc=$?
		echo $rc > "$out/$name.rc"
	done
}

guest_group() {
	run=$work/aros-$1; rm -rf "$run"
	mkdir -p "$run/inputs/C" "$run/inputs/S" "$run/inputs/out" "$run/upper" "$run/ovl-work" "$run/merged"
	# Large files go to the writable layer: emul-handler opens files read-write
	# even to read them, overlayfs then copies the whole file first, and the
	# timer signals of AROS interrupt that copy for ever.
	cp -r "$data" "$run/upper/data"
	case $1 in px*) ;; *) cp -r build/ports/fonts "$run/upper/fonts" ;; esac
	{
		echo 'FailAt 100'
		echo 'Stack 1048576'
		grep "^$1 " "$work/list" | while read -r g name bar prog args; do
			[ -f "$run/inputs/C/$prog" ] ||
				"$pair/bin/x86_64-aros-strip" --strip-unneeded -o "$run/inputs/C/$prog" "$(program aros "$prog" "$g")"
			echo "Avail >SYS:out/$name.before FLUSH"
			echo "Date >SYS:out/$name.time"
			echo "Set RC 99" # a program that does not load leaves RC alone
			echo "C:$prog >SYS:out/$name.txt *>SYS:out/$name.err $(place "$args" SYS:fonts SYS:out SYS:data)"
			echo "Echo >SYS:out/$name.rc \$RC"
			echo "Date >>SYS:out/$name.time"
			echo "Avail >SYS:out/$name.after FLUSH"
		done
		echo 'Echo done >SYS:out/done.log'
		echo 'Shutdown'
	} > "$run/inputs/S/ports-run"
	printf 'Run >NIL: Execute S:ports-run\n' > "$run/inputs/S/User-Startup"
	unshare --user --map-current-user --keep-caps --mount sh -eu -c '
		run=$1
		mount -t overlay overlay \
			-o "lowerdir=$run/inputs:$2,upperdir=$run/upper,workdir=$run/ovl-work" "$run/merged"
		cd "$run/merged"; export run t="$3"
		xvfb-run -a -n "$4" sh -c "
			timeout \"\$t\" boot/linux/AROSBootstrap & boot=\$!
			while sleep 0.5; do
				if grep -q \"Program failed\" \"\$run/serial.log\"; then
					import -window root \"\$run/failed.png\"; kill \$boot; break; fi
			done & watcher=\$!
			rc=0; wait \$boot || rc=\$?
			kill \$watcher 2>/dev/null; exit \$rc" > "$run/serial.log" 2>&1 || echo "guest rc $?" >> "$run/serial.log"
	' sh "$run" "$pair/guest" "${PORTS_TIMEOUT:-900}" "$2"
	rm -rf "$run/ovl-work" "$run/merged"
}

n=200; [ -z "${PORTS_RUN:-}" ] || n=400
for g in $groups; do
	host_group "$g" &
	guest_group "$g" $n &
	n=$((n+20))
done
wait
python3 native/ports/compare.py "$work" $groups
