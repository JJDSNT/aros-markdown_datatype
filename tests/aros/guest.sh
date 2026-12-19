#!/bin/sh
# Boot one guest: an overlay of the reference image, RUN/inputs and, for what
# the guest writes, RUN/upper. It serves the guest's requests for screenshots
# and mouse input, and leaves RUN/serial.log and the pictures.
#
# usage: tests/aros/guest.sh RUN PAIR SECONDS
set -eu
run=$1 pair=$2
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

