#!/bin/sh
# Static Pixman, HarfBuzz, Cairo and Pixman's own tests, for AROS or for the
# host with the same sources and options, so results can be compared exactly.
# Follows the recipes of AROS contrib 918b13c748: Pixman without TLS and, on
# AROS, Cairo without mutexes. Differences: static Pixman and FreeType, and no
# Fontconfig or ICU, which the renderer does not use.
#
# usage: native/ports/build.sh aros|aros-m68k|host
# Missing sources are fetched into build/ports and checked. Two directories
# come from AROS trees: freetype-2.15.0.aros (the patched FreeType in the Ports
# directory of the AROS build) and patches (cairo-1.18.4-aros.diff and
# pixman-config.h from contrib). Fonts for the tests go in build/ports/fonts.
set -eu
cd "$(dirname "$0")/../.."
root=$PWD; ports=$root/build/ports; side=$1; out=$ports/$side
cpu=x86_64 endian=little system=hosted-x86_64
[ "$side" != aros-m68k ] || { cpu=m68k; endian=big; system=amiga-m68k; }
pair=$(realpath -e "$HOME/aros-sdk/$system/current")
pixman=$ports/pixman-0.46.4; cairo=$ports/cairo-1.18.4; hb=$ports/harfbuzz-14.5.0
freetype=$ports/freetype-2.15.0.aros
jobs=${JOBS:-4}
"$HOME/aros-sdk/tools/disk-check.sh" "$ports"

mkdir -p "$ports/src"
exec 9> "$ports/src/lock"; flock 9 # the other side may be starting too
while read -r sum url; do
	f=$ports/src/${url##*/}; d=$ports/$(basename "${f%.tar.*}")
	[ -f "$f" ] || curl -fsSL -o "$f" "$url"
	echo "$sum  $f" | sha256sum -c --quiet
	if [ ! -d "$d" ]; then
		tar -C "$ports" -xf "$f"
		case $d in */cairo-*) patch -d "$d" -p1 -s < "$ports/patches/cairo-1.18.4-aros.diff" ;; esac
	fi
done <<S
d09c44ebc3bd5bee7021c79f922fe8fb2fb57f7320f55e97ff9914d2346a591c https://www.cairographics.org/releases/pixman-0.46.4.tar.gz
445ed8208a6e4823de1226a74ca319d3600e83f6369f99b14265006599c32ccb https://www.cairographics.org/releases/cairo-1.18.4.tar.xz
b7132e148358a45185c9feafd049dbaf243649d3c44414b3534d9c95d18592b9 https://github.com/harfbuzz/harfbuzz/releases/download/14.5.0/harfbuzz-14.5.0.tar.xz
ab0a6ca09f8ef70c564c8241fb5a23957886a0b53fb58412b5e07eaf07dba743 https://github.com/mesonbuild/meson/releases/download/1.12.1/meson-1.12.1.tar.gz
S
flock -u 9
for f in freetype-2.15.0.aros patches/cairo-1.18.4-aros.diff patches/pixman-config.h; do
	[ -e "$ports/$f" ] || { echo "missing $ports/$f: see the top of $0" >&2; exit 1; }
done
mkdir -p "$out/include/pixman-1" "$out/include/config" "$out/lib/pkgconfig" "$out/obj" "$out/bin"

case $side in
aros|aros-m68k) CC=$pair/bin/$cpu-aros-gcc CXX=$pair/bin/$cpu-aros-g++ AR=$pair/bin/$cpu-aros-ar
	sdk=$pair/guest/Developer ;;
host) CC=gcc CXX=g++ AR=ar ;;
*) echo "usage: $0 aros|aros-m68k|host" >&2; exit 2 ;;
esac

# compile OBJDIR FLAGS... -- FILES...: rebuild what is older than its source
compile() {
	dir=$1; shift; flags=
	while [ "$1" != -- ]; do flags="$flags $1"; shift; done; shift
	mkdir -p "$dir"
	for f; do
		o=$dir/$(basename "${f%.*}").o
		[ "$o" -nt "$f" ] || echo "$f $o"
	done | CC="$CC" CXX="$CXX" FLAGS="$flags" xargs -r -P "$jobs" -L 1 sh -c '
		case $0 in *.cc) c=$CXX ;; *) c=$CC ;; esac
		$c -O2 -g -w $FLAGS -c "$0" -o "$1" || { rm -f "$1"; exit 255; }'
}

# --- FreeType: AROS has a static library; the host builds the same source
if [ "$side" = host ]; then
	cp -r "$pair/guest/Developer/include/freetype" "$pair/guest/Developer/include/ft2build.h" "$out/include/"
	ft=$freetype/src; b=$ft/base
	compile "$out/obj/freetype" -DFT2_BUILD_LIBRARY "-I$out/include" "-I$freetype/include" -- \
		$b/ftbase.c $b/ftinit.c $b/ftdebug.c $b/ftsystem.c $b/ftbbox.c $b/ftbdf.c $b/ftbitmap.c \
		$b/ftcid.c $b/ftfstype.c $b/ftgasp.c $b/ftglyph.c $b/ftgxval.c $b/ftmm.c $b/ftotval.c \
		$b/ftpatent.c $b/ftpfr.c $b/ftstroke.c $b/ftsynth.c $b/fttype1.c $b/ftwinfnt.c \
		$ft/cache/ftcache.c $ft/gzip/ftgzip.c $ft/lzw/ftlzw.c $ft/psaux/psaux.c $ft/psnames/psnames.c \
		$ft/raster/raster.c $ft/smooth/smooth.c $ft/cff/cff.c $ft/hvf/hvf.c $ft/sfnt/sfnt.c \
		$ft/truetype/truetype.c $ft/type1/type1.c $ft/cid/type1cid.c $ft/type42/type42.c $ft/pcf/pcf.c \
		$ft/pfr/pfr.c $ft/winfonts/winfnt.c $ft/bdf/bdf.c $ft/sdf/sdf.c $ft/svg/svg.c \
		$ft/autofit/autofit.c $ft/pshinter/pshinter.c
	rm -f "$out/lib/libfreetype.a"; $AR rcs "$out/lib/libfreetype.a" "$out"/obj/freetype/*.o
	ft_cflags="-I$out/include" ft_libs="-L$out/lib -lfreetype -lpng -lz -lm"
	mkdir -p "$out/include/aros"; : > "$out/include/aros/cpu.h" # wanted by the AROS pixman-config.h
else
	ft_cflags="-I$sdk/include" ft_libs="-L$sdk/lib -lfreetype2.static -lpng -lz -lm"
fi
version=$(sed -n "s/^version_info='\([0-9:]*\)'.*/\1/p" "$freetype/builds/unix/configure.raw" | tr : .)
printf 'Name: FreeType 2\nDescription: font engine\nVersion: %s\nLibs: %s\nCflags: %s\n' \
	"$version" "$ft_libs" "$ft_cflags" > "$out/lib/pkgconfig/freetype2.pc"

# --- Pixman
cp "$pixman/pixman/pixman.h" "$out/include/pixman-1/"
sed 's/@PIXMAN_VERSION_MAJOR@/0/;s/@PIXMAN_VERSION_MINOR@/46/;s/@PIXMAN_VERSION_MICRO@/4/' \
	"$pixman/pixman/pixman-version.h.in" > "$out/include/pixman-1/pixman-version.h"
cp "$ports/patches/pixman-config.h" "$out/include/config/"
p=$pixman/pixman; set --
simd="-DUSE_SSE2=1 -DUSE_X86_MMX=1" vector="mmx sse2"
# GCC for m68k has no __BIG_ENDIAN__, the only thing pixman-config.h looks at.
[ $endian = little ] || simd=-DWORDS_BIGENDIAN=1 vector=
for f in pixman access access-accessors arm bits-image combine-float combine32 conical-gradient edge \
	edge-accessors fast-path filter general glyph gradient-walker image implementation linear-gradient \
	matrix mips noop ppc radial-gradient region16 region32 region64f riscv solid-fill timer trap utils x86 $vector
do case $f in pixman) set -- "$@" "$p/pixman.c" ;; *) set -- "$@" "$p/pixman-$f.c" ;; esac; done
# The destructor frees the implementations when a program ends or a module leaves.
pflags="-DTOOLCHAIN_SUPPORTS_ATTRIBUTE_DESTRUCTOR=1 -DPIXMAN_NO_TLS -DHAVE_CONFIG_H $simd -I$out/include -I$out/include/pixman-1 -I$out/include/config -I$p"
compile "$out/obj/pixman" $pflags -- "$@"
rm -f "$out/lib/libpixman-1.a"; $AR rcs "$out/lib/libpixman-1.a" "$out"/obj/pixman/*.o
printf 'Name: Pixman\nDescription: pixel manipulation\nVersion: 0.46.4\nLibs: -L%s -lpixman-1 -lm\nCflags: -I%s\n' \
	"$out/lib" "$out/include/pixman-1" > "$out/lib/pkgconfig/pixman-1.pc"

# --- Pixman's tests
t=$pixman/test
compile "$out/obj/pixman-test" $pflags "-I$t/utils" -- "$t/utils/utils.c" "$t/utils/utils-prng.c" \
	$(for n in $(cat "$root/native/ports/pixman-tests.txt" | cut -d' ' -f1); do echo "$t/$n.c"; done)
for n in $(cut -d' ' -f1 "$root/native/ports/pixman-tests.txt"); do
	$CC "$out/obj/pixman-test/$n.o" "$out/obj/pixman-test/utils.o" "$out/obj/pixman-test/utils-prng.o" \
		-L"$out/lib" -lpixman-1 -lm -o "$out/bin/px-$n"
done

# --- HarfBuzz: the single-file build of the same release, core and OpenType.
# HB_USE_ATEXIT without HAVE_ATEXIT: destructors of statics free its tables.
compile "$out/obj/harfbuzz" -std=c++11 -DHB_USE_ATEXIT=1 -fno-exceptions -fno-rtti -fno-threadsafe-statics -- "$hb/src/harfbuzz.cc"
rm -f "$out/lib/libharfbuzz.a"; $AR rcs "$out/lib/libharfbuzz.a" "$out/obj/harfbuzz/harfbuzz.o"
mkdir -p "$out/include/harfbuzz"; cp "$hb"/src/hb*.h "$out/include/harfbuzz/"
printf 'Name: harfbuzz\nDescription: text shaping\nVersion: 14.5.0\nLibs: -L%s -lharfbuzz -lstdc++ -lm\nCflags: -I%s\n' \
	"$out/lib" "$out/include/harfbuzz" > "$out/lib/pkgconfig/harfbuzz.pc"

# --- Cairo (no PIC, as in AROS config/conf.meson.in: its loader has no GOT relocations)
meson="python3 $ports/meson-1.12.1/meson.py"
export PKG_CONFIG_LIBDIR="$out/lib/pkgconfig"
if [ "$side" != host ]; then
	for l in libpng zlib; do sed "s|^prefix=.*|prefix=$sdk|" "$sdk/lib/pkgconfig/$l.pc" > "$out/lib/pkgconfig/$l.pc"; done
	cat > "$out/cross.txt" <<C
[binaries]
c = '$CC'
cpp = '$CXX'
ar = '$AR'
strip = '$pair/bin/$cpu-aros-strip'
pkg-config = 'pkg-config'
[properties]
needs_exe_wrapper = true
ipc_rmid_deferred_release = false
[host_machine]
system = 'aros'
cpu_family = '$cpu'
cpu = '$cpu'
endian = '$endian'
C
	machine="--cross-file $out/cross.txt"
else
	printf 'Name: libpng\nDescription: PNG\nVersion: 1.6.43\nLibs: -lpng -lz -lm\nCflags:\n' > "$out/lib/pkgconfig/libpng.pc"
	printf 'Name: zlib\nDescription: zlib\nVersion: 1.3\nLibs: -lz\nCflags:\n' > "$out/lib/pkgconfig/zlib.pc"
	machine=
fi
[ -f "$out/obj/cairo/build.ninja" ] || $meson setup "$out/obj/cairo" "$cairo" $machine --prefix="$out" --libdir=lib \
	--default-library=static -Db_staticpic=false --buildtype=debugoptimized --wrap-mode=nofallback \
	-Dfreetype=enabled -Dfontconfig=disabled -Dpng=enabled -Dzlib=enabled -Dxlib=disabled -Dxcb=disabled \
	-Dquartz=disabled -Ddwrite=disabled -Dtee=disabled -Dglib=disabled -Dspectre=disabled -Dlzo=disabled \
	-Dsymbol-lookup=disabled -Dtests=disabled -Dgtk2-utils=disabled -Dgtk_doc=false
ninja -C "$out/obj/cairo" -j "$jobs" install
echo "$side: ports built in $out"
