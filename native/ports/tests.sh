#!/bin/sh
# Build the renderer's test programs against the ports of native/ports/build.sh.
# usage: native/ports/tests.sh aros|host [cairo]   (cairo: the profile without bidi)
#   SANITIZE=1   host only: with the address and undefined behaviour sanitizers
set -eu
cd "$(dirname "$0")/../.."
side=$1; ports=$PWD/build/ports/$side; build=build/render-$side bidi=1
[ "${2:-}" != cairo ] || { build=$build-cairo; bidi=0; }
if [ "${SANITIZE:-0}" = 1 ]; then
	build=$build-san
	export CFLAGS='-O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined' LDFLAGS=-fsanitize=address,undefined
fi
pair=$(realpath -e "$HOME/aros-sdk/hosted-x86_64/current")
export PKG_CONFIG_LIBDIR="$ports/lib/pkgconfig"
case $side in
aros) cc=$pair/bin/x86_64-aros-gcc ar=$pair/bin/x86_64-aros-ar ;;
host) cc=gcc ar=ar ;;
*) echo "usage: $0 aros|host" >&2; exit 2 ;;
esac
common() {
	make -j"${JOBS:-4}" BUILD=$build BIDI=$bidi CC="$cc" AR="$ar" \
		HB_CFLAGS="$(pkg-config --cflags harfbuzz)" HB_LIBS="$(pkg-config --static --libs harfbuzz)" \
		CAIRO_CFLAGS="$(pkg-config --cflags cairo freetype2)" \
		CAIRO_LIBS="$(pkg-config --static --libs cairo freetype2)" "$@"
}
targets=; for t in test-hb test-cairo amdt-render test-unicode test-display-unicode test-itemize test-linebreak \
	test-bidi test-bidi-properties test-bidi-alloc test-bidi-shape test-bidi-wrap test-bidi-geometry \
	test-bidi-page test-bidi-literal test-bidi-viewer; do targets="$targets $build/$t"; done
mkdir -p $build
long_texts() { $cc ${CFLAGS:--O2} ${LDFLAGS:-} -Wall -Wextra -Werror -Iinclude $(pkg-config --cflags cairo freetype2) tests/cancel_latency.c \
	$build/libamdt-view.a $build/libamdt.a $(pkg-config --static --libs harfbuzz cairo freetype2) -o $build/cancel-latency
	wrap=-Wl,--wrap=amdt_display_get_run,--wrap=amdt_get_node,--wrap=hb_shape
	$cc ${CFLAGS:--O2} ${LDFLAGS:-} -Wall -Wextra -Werror -Iinclude $(pkg-config --cflags harfbuzz cairo freetype2) $wrap tests/test_growth.c \
	$build/libamdt-view.a $build/libamdt.a $(pkg-config --static --libs harfbuzz cairo freetype2) -o $build/test-growth; }
if [ $bidi = 0 ]; then # the same Unicode corpora, but for the bidirectional ones
	targets=; for t in test-hb test-unicode test-display-unicode test-itemize test-linebreak test-ltr; do targets="$targets $build/$t"; done
	common $targets $build/page-hash $build/libamdt-view.a $build/libamdt.a; long_texts; exit
fi
common $targets $build/page-hash $build/libamdt-view.a $build/libamdt.a
long_texts
common UNICODE_BREAKS=1 $build/test-cairo-unicode $build/amdt-render-unicode

[ "${SANITIZE:-0}" = 0 ] || exit 0 # the next program replaces malloc itself
wrap=-Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free
objects="$build/amdt_cairo.o $build/amdt_hb.o $build/libamdt.a"
cflags="-std=gnu11 -O2 -g -Wall -Wextra -Werror -Iinclude $(pkg-config --cflags cairo)"
libs=$(pkg-config --static --libs harfbuzz cairo freetype2)
if [ "$side" = aros ]; then
	# the allocator of the class, so that its memory behaviour is what is tested
	$cc $cflags -fno-builtin -c native/memory.c -o $build/memory.o
	objects="$build/memory.o $objects"
	$cc $cflags -Wno-pointer-sign tests/aros/rendering.c $objects $libs -o $build/rendering
fi
$cc $cflags $wrap tests/test_render_memory.c $objects $libs -o $build/test-render-memory
