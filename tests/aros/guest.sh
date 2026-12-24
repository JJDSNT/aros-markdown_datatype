#!/bin/sh
# Boot one guest: an overlay of the reference image, RUN/inputs and, for what
# the guest writes, RUN/upper. It serves the guest's requests for screenshots
# and mouse input, and leaves RUN/serial.log and the pictures.
#
# usage: tests/aros/guest.sh RUN PAIR SECONDS
#   EMU  the unpacked Amiberry, for an amiga-m68k pair. An emulator is not an
#        Amiga: what it shows of byte order, of 32 bits and of the logic holds;
#        times do not. AMIGA=fast (default) runs as fast as this computer can;
#        AMIGA=a3000 keeps the pace of a 68030 at 25 MHz and has a graphics
#        card, with FAST_MB of memory (default 64). The guest makes its own mouse and key events there.
set -eu
run=$1 pair=$2
if [ -d "$pair/guest/boot/amiga" ]; then
	emu=${EMU:-$HOME/emu/amiberry-dl/squashfs-root}
	case ${AMIGA:-fast} in
	fast) machine="-s cpu_type=68030 -s cpu_model=68030 -s fpu_model=0 -s mmu_model=0 -s cpu_speed=max -s cpu_compatible=false -s cachesize=16384
		-s cycle_exact=false -s cpu_cycle_exact=false -s cpu_memory_cycle_exact=false -s blitter_cycle_exact=false -s chipmem_size=4 -s z3mem_size=64" ;;
	a3000) machine="-s chipmem_size=4 -s z3mem_size=${FAST_MB:-64} -s cpu_speed=real -s cpu_multiplier=0 -s cpu_frequency=25000000 -s gfxcard_type=ZorroIII -s gfxcard_size=8" ;;
	esac
	mkdir -p "$run/home"; mkdir -m 700 "$run/xdg"
	unshare --user --map-current-user --keep-caps --mount --pid --fork --net --kill-child sh -eu -c '
		run=$1; image=$2; t=$3; emu=$4; out=$run/upper/out
		mount -t overlay overlay \
			-o "lowerdir=$run/inputs:$image,upperdir=$run/upper,workdir=$run/ovl-work" "$run/merged"
		ip link set lo up
		Xvfb -displayfd 3 3> "$run/display" -screen 0 800x600x24 -nolisten unix -listen tcp -ac > "$run/xvfb.log" 2>&1 &
		i=0; while [ ! -s "$run/display" ] && [ $i -lt 600 ]; do sleep 0.1; i=$((i + 1)); done
		export DISPLAY=127.0.0.1:$(cat "$run/display") XDG_RUNTIME_DIR=$run/xdg SDL_VIDEODRIVER=x11 HOME=$run/home
		unset WAYLAND_DISPLAY
		# shellcheck disable=SC2086
		"$emu/AppRun" --log -G -r "$image/boot/amiga/aros-rom.bin" -K "$image/boot/amiga/aros-ext.bin" --model A3000 \
			$5 -s sound_output=none -s "filesystem2=rw,DH0:System:$run/merged,10" > "$run/serial.log" 2>&1 &
		i=0
		while [ ! -s "$out/done.log" ] && [ $i -lt $((t * 5)) ]; do
			sleep 0.2; i=$((i + 1))
			for q in "$run"/merged/out/*.req; do
				[ -f "$q" ] || continue
				n=$(basename "$q" .req)
				sleep 0.3; import -window root "$run/$n.png"
				rm "$q"; : > "$run/merged/out/$n.ok"
			done
		done
		sleep 1; echo "seconds=$((i / 5))" >> "$run/manifest.txt"
		import -window root "$run/last.png"
	' sh "$run" "$pair/guest" "$3" "$emu" "$machine" || true
	chmod -R u+rwx "$run/ovl-work" 2>/dev/null || true
	rm -rf "$run/ovl-work" "$run/merged" "$run/home" "$run/xdg"
	exit 0
fi
unshare --user --map-current-user --keep-caps --mount sh -eu -c '
	run=$1; image=$2
	mount -t overlay overlay \
		-o "lowerdir=$run/inputs:$image,upperdir=$run/upper,workdir=$run/ovl-work" "$run/merged"
	cd "$run/merged"
	rc=0
	export run t="$3"
	# The guest asks for a screenshot (empty out/NAME.req) or for mouse input
	# (xdotool arguments in it) and waits for NAME.ok.
	xvfb-run -a sh -c "
		timeout \"\$t\" boot/linux/AROSBootstrap & boot=\$!
		while sleep 0.1; do
			# A crashed guest waits for a user: end it.
			if grep -q \"Program failed\" \"\$run/serial.log\"; then kill \$boot; break; fi
			for q in out/*.req; do
				[ -f \"\$q\" ] || continue
				n=\${q%.req}
				if [ -s \"\$q\" ]; then xdotool \$(cat \"\$q\")
				else sleep 0.3; import -window root \"\$run/\${n#out/}.png\"; fi
				rm \"\$q\"; : > \"\$n.ok\"
			done
		done & watcher=\$!
		rc=0; wait \$boot || rc=\$?
		kill \$watcher 2>/dev/null; exit \$rc" > "$run/serial.log" 2>&1 || rc=$?
	echo "bootstrap_rc=$rc" >> "$run/manifest.txt"
' sh "$run" "$pair/guest" "$3"
rm -rf "$run/ovl-work" "$run/merged"

