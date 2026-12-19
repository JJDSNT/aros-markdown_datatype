#!/bin/sh
# Code and data that each path brings into a program, on hosted AROS, and the
# size of our own objects for a 32-bit processor (i386; no m68k compiler here). After build.sh aros.
set -eu
cd "$(dirname "$0")/../.."
pair=$(realpath -e "$HOME/aros-sdk/hosted-x86_64/current"); cc=$pair/bin/x86_64-aros-gcc
out=build/comparison-aros/sizes; rm -rf $out; mkdir -p $out
export PKG_CONFIG_LIBDIR="$PWD/build/ports/aros/lib/pkgconfig"
inc="-Ibuild/deps/md4c -Ibuild/deps/unibreak-8.0.1 -Ibuild/deps/sheenbidi-3.0.0/Headers/SheenBidi -Ibuild/deps/sheenbidi-3.0.0/Headers $(pkg-config --cflags harfbuzz cairo freetype2)"
libs=$(pkg-config --static --libs harfbuzz cairo freetype2); render=build/render-aros
text='extern int amdt_textrows_build();'; calls='amdt_textrows_build();'
printf 'int main(void){return 0;}\n' > $out/none.c
printf '%s int main(void){return %s}\n' "$text" "$calls" > $out/text.c
printf 'extern int amdt_cairo_page_build(),amdt_cairo_render_ex(),amdt_cairo_font_create();int main(void){return amdt_cairo_page_build()+amdt_cairo_render_ex()+amdt_cairo_font_create();}\n' > $out/original.c
printf 'extern int amdt_cairo_bidi_page_build(),amdt_cairo_bidi_page_render(),amdt_cairo_font_create();int main(void){return amdt_cairo_bidi_page_build()+amdt_cairo_bidi_page_render()+amdt_cairo_font_create();}\n' > $out/bidi.c
for v in plain optimized; do
	src=build/comparison-aros/$v; mkdir -p $out/$v
	$cc -std=gnu11 -O2 $inc -I$src/include -DAMDT_WITH_UNIBREAK=1 -c $src/src/amdt_cairo.c -o $out/$v/cairo-original.o
	rm -f $out/$v/ours.a
	$pair/bin/x86_64-aros-ar rcs $out/$v/ours.a $(ls $src/*.o | grep -v '/amdt_cairo.o') $render/md4c.o $render/entity.o $render/sheenbidi.o $render/ub-*.o
	for p in none text original bidi; do
		case $p in original) cairo=$out/$v/cairo-original.o ;; bidi) cairo=$src/amdt_cairo.o ;; *) cairo= ;; esac
		$cc -O2 -std=gnu89 -w $out/$p.c $cairo $out/$v/ours.a $libs -o $out/$v/$p
		$pair/bin/x86_64-aros-size $out/$v/$p | awk -v n="$v $p" 'NR==2{print n, "text", $1, "data", $2, "bss", $3}'
	done
done
for v in plain optimized; do src=build/comparison-aros/$v; mkdir -p $out/i386-$v
	for f in $src/src/*.c; do
		$cc -m32 -std=gnu11 -O2 -w $inc -I$src/include -DAMDT_WITH_BIDI_SHAPING=1 -DAMDT_WITH_UNIBREAK=1 -c "$f" -o "$out/i386-$v/$(basename "$f" .c).o" 2>/dev/null || echo "i386: $(basename "$f") not compiled"
	done
	size $out/i386-$v/*.o | awk -v v=$v 'NR>1{n=$6;sub(/.*\//,"",n);print "i386", v, n, $1+$2}'
done
