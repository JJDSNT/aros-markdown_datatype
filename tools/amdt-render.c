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
    amdt_selection selection;
    amdt_cairo_render_options render_options={NULL,1};
    host_fonts fonts={0};
    unsigned char *source=NULL;
    size_t length;
    unsigned long width;
    uint32_t height;
    char *end;
    amdt_status status=AMDT_INVALID_ARGUMENT;
    if(argc!=5 && argc!=6) {
        fprintf(stderr,"usage: %s input.md output.png width-px dejavu-font-dir [selection-substring]\n",argv[0]);
        return 2;
    }
    errno=0; width=strtoul(argv[3],&end,10);
    if(errno || !*argv[3] || *end || width<1 || width>4096) goto done;
    status=read_bytes(argv[1],4u*1024u*1024u,&source,&length);
    if(status!=AMDT_OK) goto done;
    amdt_options_init(&options); options.gfm=1; options.footnotes=1;
    status=amdt_parse(source,length,&options,&doc);
    if(status!=AMDT_OK) goto done;
    status=host_fonts_load(argv[4],&fonts);
    if(status!=AMDT_OK) goto done;
    status=amdt_cairo_page_build(doc,&fonts.fonts,(uint32_t)width,&page);
    if(status!=AMDT_OK) goto done;
    height=amdt_cairo_page_height(page);
    if(height>4096) { status=AMDT_LIMIT; goto done; }
    if(!height) height=1;
    if(argc==6) {
        uint32_t i;
        size_t n=strlen(argv[5]);
        status=AMDT_INVALID_ARGUMENT;
        if(!n) goto done;
        /* Diagnostic only: locate the first exact semantic text substring.
         * A native requester uses drag carets instead, not substring search. */
        for(i=0;i<amdt_node_count(doc);++i) {
            const amdt_node *node=amdt_get_node(doc,i);
            amdt_view v=amdt_string(doc,node->text);
            size_t j;
            if(n>v.length) continue;
            for(j=0;j<=v.length-n;++j)
                if(!memcmp(v.data+j,argv[5],n)) {
                    amdt_caret a={i,(uint32_t)j},b={i,(uint32_t)(j+n)};
                    status=amdt_selection_init(doc,a,b,&selection);
                    if(status==AMDT_OK) render_options.selection=&selection;
                    break;
                }
            if(status==AMDT_OK) break;
        }
        if(status!=AMDT_OK) goto done;
    }
    status=amdt_cairo_render_ex(page,(uint32_t)width,height,0,0,&render_options,&bitmap);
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
