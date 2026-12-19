/* HarfBuzz 14.5.0 reports a failed allocation for a run of 524,289 to
 * 1,048,575 characters that has kerning, with memory to spare. hb_buffer_t::enter()
 * puts length * 4096 in `int max_ops`; from 2^31 on it is negative.
 * HarfBuzz 15.2.0 computes it in 64 bits and clamps it.
 *   cc harfbuzz_max_ops.c $(pkg-config --cflags --libs harfbuzz) -o probe && ./probe DejaVuSans.ttf
 * Every line must say 1. Returns 1 when one does not. */
#include <hb.h>
#include <stdio.h>
#include <stdlib.h>

int main(int argc,char **argv)
{
    static const unsigned lengths[]={524287,524288,524289,1048575,1048576};
    hb_blob_t *blob=argc==2?hb_blob_create_from_file_or_fail(argv[1]):NULL;
    hb_face_t *face=hb_face_create(blob,0);
    hb_font_t *font=hb_font_create(face);
    unsigned i,k,bad=0;
    if(!blob) return 2;
    for(i=0;i<sizeof(lengths)/sizeof(lengths[0]);i++) {
        char *text=malloc(lengths[i]);
        hb_buffer_t *buffer=hb_buffer_create();
        int ok;
        if(!text) return 2;
        for(k=0;k<lengths[i];k++) text[k]="unbreakable"[k%11];
        hb_buffer_add_utf8(buffer,text,(int)lengths[i],0,(int)lengths[i]);
        hb_buffer_guess_segment_properties(buffer);
        hb_shape(font,buffer,NULL,0);
        ok=hb_buffer_allocation_successful(buffer); bad+=!ok;
        printf("%u characters: %d\n",lengths[i],ok);
        hb_buffer_destroy(buffer); free(text);
    }
    hb_font_destroy(font); hb_face_destroy(face); hb_blob_destroy(blob);
    return bad!=0;
}
