#!/bin/sh
# Build costs for one side, after native/ports/build.sh and native/ports/tests.sh,
# from three sources: plain = the code that was compared, optimized = the same
# with transferable.patch, product = the code as it is now.
# usage: research/compositor-comparison/build.sh host|aros
set -eu
base=4e744ce # what transferable.patch applies to
here=$(cd "$(dirname "$0")" && pwd); cd "$here/../.."
side=$1; out=$PWD/build/comparison-$side; render=build/render-$side
pair=$(realpath -e "$HOME/aros-sdk/hosted-x86_64/current")
export PKG_CONFIG_LIBDIR="$PWD/build/ports/$side/lib/pkgconfig"
case $side in
host) cc=gcc; wrap="-pthread -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free" ;;
aros) cc=$pair/bin/x86_64-aros-gcc; wrap= ;;
*) exit 2 ;;
esac
flags="-std=gnu11 -O2 -g -DMD4C_USE_UTF8 -Wall -Wextra -Werror -Ibuild/deps/md4c -Ibuild/deps/unibreak-8.0.1 $(pkg-config --cflags harfbuzz cairo freetype2)"
third="$render/md4c.o $render/entity.o $render/sheenbidi.o $(ls $render/ub-*.o)"
libs=$(pkg-config --static --libs harfbuzz cairo freetype2)
mkdir -p "$out"
rm -rf "$out/plain" "$out/optimized" "$out/product"
for v in plain optimized product; do
	mkdir -p "$out/$v"
	if [ $v = product ]; then cp -r src include "$out/$v/"; else git archive $base src include | tar x -C "$out/$v"; fi
	define=
	[ $v != optimized ] || { patch -s -d "$out/$v" -p1 < "$here/transferable.patch"; define=-DOPTIMIZED; }
	for f in amdt amdt_layout amdt_selection amdt_display amdt_action amdt_syntax amdt_textrows amdt_hb \
		amdt_unicode amdt_itemize amdt_display_unicode amdt_bidi amdt_bidi_shape amdt_bidi_wrap \
		amdt_bidi_geometry amdt_cairo amdt_cairo_bidi_page; do
		# the original with all it can do: mixed scripts and CJK breaks
		$cc $flags -I"$out/$v/include" -Ibuild/deps/sheenbidi-3.0.0/Headers/SheenBidi -Ibuild/deps/sheenbidi-3.0.0/Headers \
			-DAMDT_WITH_BIDI_SHAPING=1 -DAMDT_WITH_UNIBREAK=1 -c "$out/$v/src/$f.c" -o "$out/$v/$f.o" &
	done
	wait
	$cc $flags $define -I"$out/$v/include" -Itools $wrap "$here/costs.c" "$out/$v"/*.o $third $libs -o "$out/costs-$v"
done
[ $side = host ] || exit 0
wrapped=$(grep -oE '__wrap_[a-z_]+|^STAGE\([a-z_]+,[A-Z_]+,[a-z_]+' "$here/profile.c" | sed 's/__wrap_//;s/.*,//' | sort -u |
	sed '/^$/d;s/^/-Wl,--wrap=/')
for v in plain optimized product; do
	$cc $flags -I"$out/$v/include" -Itools $wrapped "$here/profile.c" "$out/$v"/*.o $third $libs -o "$out/profile-$v"
done
