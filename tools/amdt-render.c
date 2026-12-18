/* Optional Linux/host diagnostic: actual Markdown -> image, no web browser. */
#include "host_fonts.h"
#include <cairo.h>
#include <errno.h>

int main(int argc,char **argv)
{
    amdt_document *doc=NULL;
    amdt_cairo_page *page=NULL;
    amdt_cairo_bitmap *bitmap=NULL;
    amdt_options options;
    host_fonts fonts={0};
    unsigned char *source=NULL;
    size_t length;
    unsigned long width;
    uint32_t height;
    char *end;
    amdt_status status=AMDT_INVALID_ARGUMENT;
    if(argc!=5) {
        fprintf(stderr,"usage: %s input.md output.png width-px dejavu-font-dir\n",argv[0]);
        return 2;
    }
    errno=0; width=strtoul(argv[3],&end,10);
    if(errno || !*argv[3] || *end || width<1 || width>4096) goto done;
    status=read_bytes(argv[1],4u*1024u*1024u,&source,&length);
    if(status!=AMDT_OK) goto done;
    amdt_options_init(&options); options.gfm=1;
    status=amdt_parse(source,length,&options,&doc);
    if(status!=AMDT_OK) goto done;
    status=host_fonts_load(argv[4],&fonts);
    if(status!=AMDT_OK) goto done;
    status=amdt_cairo_page_build(doc,&fonts.fonts,(uint32_t)width,&page);
    if(status!=AMDT_OK) goto done;
    height=amdt_cairo_page_height(page);
    if(height>4096) { status=AMDT_LIMIT; goto done; }
    if(!height) height=1;
    status=amdt_cairo_render(page,(uint32_t)width,height,0,0,&bitmap);
    if(status!=AMDT_OK) goto done;
    status=amdt_cairo_bitmap_png(bitmap,argv[2]);
    if(status==AMDT_OK)
        printf("Rendered %lux%u pixels; %u lines and %u shaped spans\n",width,height,
            amdt_layout_line_count(amdt_cairo_page_layout(page)),
            amdt_layout_fragment_count(amdt_cairo_page_layout(page)));
done:
    if(status!=AMDT_OK) fprintf(stderr,"render: %s\n",amdt_status_name(status));
    amdt_cairo_bitmap_free(bitmap);
    amdt_cairo_page_free(page);
    host_fonts_free(&fonts);
    amdt_free(doc); free(source);
    /* Host CLI alone owns this process. Never reset Cairo global state in a
     * resident library or shared application's normal rendering path. */
    cairo_debug_reset_static_data();
    return status==AMDT_OK?0:1;
}
