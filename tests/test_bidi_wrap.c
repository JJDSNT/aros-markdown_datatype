#include "amdt_cairo_bidi.h"
#include "../tools/host_fonts.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if(!(x)) { fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while(0)
#define OK(x) CHECK((x)==AMDT_OK)
#define RUN(f) do { f(); puts("PASS " #f); ++groups; } while(0)

static amdt_hb_font *regular,*bold,*cjk;
static host_fonts cairo_fonts;
static const char *png_path;
static amdt_hb_font *load_hb(const char *path)
{
    unsigned char *bytes=NULL; size_t n=0; amdt_hb_font *f=NULL;
    CHECK(read_bytes(path,64u*1024u*1024u,&bytes,&n)==AMDT_OK);
    CHECK(amdt_hb_font_create(bytes,n,0,16,&f)==AMDT_OK);
    free(bytes); return f;
}
static const amdt_hb_font *select_hb(void *ctx,amdt_style style,uint32_t candidate,const void **cookie)
{
    const amdt_hb_font *f=NULL;
    (void)ctx;
    if(candidate==0) f=(style.flags&AMDT_STYLE_STRONG)?bold:regular;
    if(candidate==1) f=cjk;
    *cookie=f; return f;
}
static const amdt_bidi_shape_fonts fonts={NULL,select_hb,NULL,0};

typedef struct {
    amdt_document *doc;
    amdt_display *display;
    amdt_bidi_shape_analysis *analysis;
} fixture;
static fixture build(const char *md,amdt_bidi_direction dir)
{
    fixture f={0}; amdt_options o;
    amdt_options_init(&o); o.gfm=1;
    CHECK(amdt_parse(md,strlen(md),&o,&f.doc)==AMDT_OK);
    CHECK(amdt_display_build(f.doc,amdt_get_node(f.doc,0)->first_child,NULL,&f.display)==AMDT_OK);
    CHECK(amdt_bidi_shape_analyze(f.display,dir,&f.analysis)==AMDT_OK);
    return f;
}
static void release(fixture *f)
{
    amdt_bidi_shape_analysis_free(f->analysis); amdt_display_free(f->display); amdt_free(f->doc);
}
static amdt_bidi_wrapped *wrap(const fixture *f,uint32_t width)
{
    amdt_bidi_wrap_options o; amdt_bidi_wrapped *w=NULL;
    amdt_bidi_wrap_options_init(&o); o.width=width;
    CHECK(amdt_bidi_wrap_build(f->analysis,&fonts,&o,&w)==AMDT_OK && w);
    return w;
}
static uint32_t width_of(const fixture *f,uint32_t paragraph,uint32_t start,uint32_t length)
{
    amdt_bidi_shaped_line *l=NULL;
    uint32_t width;
    CHECK(amdt_bidi_shape_line(f->analysis,paragraph,start,length,&fonts,&l)==AMDT_OK);
    width=amdt_bidi_shaped_width(l); amdt_bidi_shaped_line_free(l); return width;
}
/* Compare the committed line shape to an independent fresh shape of
 * exactly its final byte range; compare glyph identities, metrics,
 * offsets/levels and logical coverage, not only measured widths. */
static void exact_shape(const fixture *f,const amdt_bidi_wrapped_line *l)
{
    amdt_bidi_shaped_line *fresh=NULL;
    uint32_t i,j,n;
    unsigned char *seen;
    if(!l->visible_length) { CHECK(!l->shaped && (l->flags&AMDT_WRAP_EMPTY)); return; }
    CHECK(l->shaped && !(l->flags&AMDT_WRAP_EMPTY));
    CHECK(amdt_bidi_shape_line(f->analysis,l->paragraph,l->offset,l->visible_length,&fonts,&fresh)==AMDT_OK);
    CHECK(amdt_bidi_shaped_width(fresh)==l->width &&
          amdt_bidi_shaped_ascent(fresh)==l->ascent && amdt_bidi_shaped_descent(fresh)==l->descent);
    n=amdt_bidi_shaped_count(fresh);
    CHECK(n==amdt_bidi_shaped_count(l->shaped));
    seen=calloc(l->visible_length,1); CHECK(seen);
    for(i=0;i<n;i++) {
        const amdt_bidi_shaped_item *a=amdt_bidi_shaped_get(l->shaped,i);
        const amdt_bidi_shaped_item *b=amdt_bidi_shaped_get(fresh,i);
        CHECK(a->offset==b->offset && a->length==b->length && a->x==b->x &&
              a->level==b->level && a->script_tag==b->script_tag && a->link==b->link &&
              a->face_cookie==b->face_cookie && a->run->count==b->run->count);
        CHECK(a->offset>=l->offset && a->offset<l->offset+l->visible_length &&
              a->length<=l->offset+l->visible_length-a->offset);
        for(j=0;j<a->length;j++) CHECK(!seen[a->offset-l->offset+j]++);
        for(j=0;j<a->run->count;j++) {
            const amdt_hb_glyph *g=&a->run->glyphs[j],*h=&b->run->glyphs[j];
            CHECK(g->glyph==h->glyph && g->cluster==h->cluster && g->x_advance==h->x_advance &&
                  g->y_advance==h->y_advance && g->x_offset==h->x_offset && g->y_offset==h->y_offset);
        }
    }
    for(i=0;i<l->visible_length;i++) CHECK(seen[i]==1);
    free(seen); amdt_bidi_shaped_line_free(fresh);
}
static void validate(const fixture *f,const amdt_bidi_wrapped *w,uint32_t width,int exact)
{
    size_t n;
    const unsigned char *flags=amdt_bidi_shape_boundaries(f->analysis,&n);
    uint32_t i,offset=0,y=0,max_width=0;
    for(i=0;i<amdt_bidi_wrap_count(w);i++) {
        const amdt_bidi_wrapped_line *l=amdt_bidi_wrap_get(w,i);
        const amdt_bidi_paragraph *p=amdt_bidi_get_paragraph(amdt_bidi_shape_resolved(f->analysis),l->paragraph);
        amdt_selection selection;
        CHECK(l->offset==offset && l->length>0 && l->visible_length<=l->length);
        CHECK(l->length<=n-offset && l->base_level==p->base_level);
        CHECK((!offset || (flags[offset-1]&AMDT_U_GRAPHEME)) && flags[offset+l->length-1]&AMDT_U_GRAPHEME);
        if(l->visible_length) CHECK(flags[offset+l->visible_length-1]&AMDT_U_GRAPHEME);
        CHECK(l->width>width?l->flags&AMDT_WRAP_OVERFLOW:!(l->flags&AMDT_WRAP_OVERFLOW));
        if(l->flags&AMDT_WRAP_SOFT) CHECK(flags[offset+l->length-1]&AMDT_U_SOFT);
        CHECK(l->y==y && l->ascent+l->descent>0);
        CHECK(amdt_display_selection(f->display,offset,offset+l->length,&selection)==AMDT_OK);
        if(exact) exact_shape(f,l);
        y+=l->ascent+l->descent+4u*64u;
        offset+=l->length;
        if(l->width>max_width) max_width=l->width;
    }
    CHECK(offset==n && amdt_bidi_wrap_width(w)==max_width);
    CHECK(amdt_bidi_wrap_height(w)==(i?y-4u*64u:0));
}
static void exact_fit_and_trimming(void)
{
    fixture f=build("AA AA",AMDT_BIDI_LTR);
    uint32_t width=width_of(&f,0,0,2);
    amdt_bidi_wrapped *w=wrap(&f,width),*narrow=wrap(&f,width-1);
    const amdt_bidi_wrapped_line *l;
    CHECK(amdt_bidi_wrap_count(w)==2 && amdt_bidi_wrap_count(narrow)==2);
    l=amdt_bidi_wrap_get(w,0);
    CHECK(l->offset==0 && l->length==3 && l->visible_length==2 &&
          l->width==width && l->flags==AMDT_WRAP_SOFT);
    CHECK(amdt_bidi_wrap_get(w,1)->length==2 && amdt_bidi_wrap_get(w,1)->visible_length==2);
    CHECK(amdt_bidi_wrap_get(narrow,0)->flags&AMDT_WRAP_OVERFLOW);
    CHECK(amdt_bidi_wrap_get(narrow,1)->flags&AMDT_WRAP_OVERFLOW);
    validate(&f,w,width,1); validate(&f,narrow,width-1,1);
    amdt_bidi_wrap_free(w); amdt_bidi_wrap_free(narrow); release(&f);
}
static void mixed_reflow_and_logical_copy(void)
{
    fixture f=build("[שלום](#) **مرحبا** 123 ABC DEF שלום 456",AMDT_BIDI_AUTO_LTR);
    amdt_bidi_wrapped *wide=wrap(&f,600u*64),*narrow=wrap(&f,100u*64);
    uint32_t i,linked=0,latin=0;
    amdt_view v=amdt_display_text(f.display);
    amdt_selection sel;
    char copied[128]; size_t n;
    CHECK(amdt_bidi_wrap_count(wide)==1 && amdt_bidi_wrap_count(narrow)>2);
    validate(&f,wide,600u*64,1); validate(&f,narrow,100u*64,1);
    for(i=0;i<amdt_bidi_wrap_count(narrow);i++) {
        const amdt_bidi_wrapped_line *l=amdt_bidi_wrap_get(narrow,i);
        uint32_t j;
        CHECK(l->base_level==1);
        for(j=0;j<amdt_bidi_shaped_count(l->shaped);j++) {
            const amdt_bidi_shaped_item *item=amdt_bidi_shaped_get(l->shaped,j);
            if(item->link!=AMDT_NONE) linked++;
            if(!(item->level&1)) latin++;
        }
    }
    CHECK(linked && latin);
    CHECK(amdt_display_selection(f.display,0,(uint32_t)v.length,&sel)==AMDT_OK);
    CHECK(amdt_selection_copy(f.doc,&sel,copied,sizeof(copied),&n)==AMDT_OK && n==v.length &&
          !memcmp(copied,v.data,n));
    printf("  mixed RTL paragraph: %u -> %u lines, logical copy %zu bytes\n",
           amdt_bidi_wrap_count(wide),amdt_bidi_wrap_count(narrow),n);
    amdt_bidi_wrap_free(wide); release(&f);
    CHECK(amdt_bidi_wrap_get(narrow,0)->shaped!=NULL); /* owned plans */
    amdt_bidi_wrap_free(narrow);
}
static void cjk_grapheme_code(void)
{
    fixture f=build("漢（[字](#)）漢",AMDT_BIDI_LTR);
    uint32_t width=width_of(&f,0,0,3);
    amdt_bidi_wrapped *w=wrap(&f,width);
    const amdt_bidi_wrapped_line *l;
    CHECK(amdt_bidi_wrap_count(w)==3);
    l=amdt_bidi_wrap_get(w,1);
    CHECK(l->offset==3 && l->visible_length==9 && l->flags&AMDT_WRAP_OVERFLOW);
    validate(&f,w,width,1); amdt_bidi_wrap_free(w); release(&f);
    f=build("[a](#)́ 漢",AMDT_BIDI_LTR);
    width=width_of(&f,0,0,3); w=wrap(&f,width);
    CHECK(amdt_bidi_wrap_count(w)==2 && amdt_bidi_wrap_get(w,0)->visible_length==3);
    CHECK(amdt_bidi_shaped_get(amdt_bidi_wrap_get(w,0)->shaped,0)->run->count==1);
    validate(&f,w,width,1); amdt_bidi_wrap_free(w); release(&f);
    f=build("a `one two` b",AMDT_BIDI_LTR);
    w=wrap(&f,20u*64); CHECK(amdt_bidi_wrap_count(w)==3);
    l=amdt_bidi_wrap_get(w,1);
    CHECK(l->offset==2 && l->visible_length==7 && l->length==8 && (l->flags&AMDT_WRAP_OVERFLOW));
    validate(&f,w,20u*64,1); amdt_bidi_wrap_free(w); release(&f);
    f=build("a b",AMDT_BIDI_LTR); w=wrap(&f,1);
    CHECK(amdt_bidi_wrap_count(w)==1 && amdt_bidi_wrap_get(w,0)->flags&AMDT_WRAP_OVERFLOW);
    validate(&f,w,1,1); amdt_bidi_wrap_free(w); release(&f);
}
static void mandatory_and_empty(void)
{
    fixture f=build("אב\xe2\x80\xa8" "ABC\xe2\x80\xa8\xe2\x80\xa8" "DEF  \nxyz",AMDT_BIDI_AUTO_LTR);
    amdt_bidi_wrapped *w=wrap(&f,600u*64);
    uint32_t i;
    CHECK(amdt_bidi_wrap_count(w)==5);
    for(i=0;i<4;i++) {
        const amdt_bidi_wrapped_line *l=amdt_bidi_wrap_get(w,i);
        CHECK(l->base_level==1 && l->flags&AMDT_WRAP_HARD);
        CHECK(l->paragraph==0);
    }
    CHECK(!amdt_bidi_wrap_get(w,2)->visible_length && !amdt_bidi_wrap_get(w,2)->shaped);
    CHECK(amdt_bidi_wrap_get(w,3)->flags&AMDT_WRAP_PARAGRAPH_END);
    CHECK(amdt_bidi_wrap_get(w,4)->base_level==0 && !(amdt_bidi_wrap_get(w,4)->flags&AMDT_WRAP_HARD));
    validate(&f,w,600u*64,1); amdt_bidi_wrap_free(w); release(&f);
    f=build("a\xe2\x80\xa8",AMDT_BIDI_LTR); w=wrap(&f,600u*64);
    CHECK(amdt_bidi_wrap_count(w)==1 &&
          amdt_bidi_wrap_get(w,0)->flags==(AMDT_WRAP_HARD|AMDT_WRAP_PARAGRAPH_END));
    validate(&f,w,600u*64,1); amdt_bidi_wrap_free(w); release(&f);
    f=build("[](#)",AMDT_BIDI_LTR);
    w=wrap(&f,600u*64);
    CHECK(amdt_display_text(f.display).length==0 && !amdt_bidi_wrap_count(w) && !amdt_bidi_wrap_height(w));
    validate(&f,w,600u*64,1); amdt_bidi_wrap_free(w); release(&f);
}
static int cancel_after(void *context)
{
    unsigned *calls=context;
    return ++*calls>=6;
}
static void budgets_and_cancel(void)
{
    fixture f=build("AA [AA](#) AA AA",AMDT_BIDI_LTR);
    amdt_bidi_wrap_options o;
    amdt_bidi_wrapped *w=(amdt_bidi_wrapped *)1;
    unsigned calls=0;
    amdt_bidi_wrap_options_init(&o); o.width=64*40; o.max_probes=1;
    CHECK(amdt_bidi_wrap_build(f.analysis,&fonts,&o,&w)==AMDT_LIMIT && !w);
    amdt_bidi_wrap_options_init(&o); o.max_probe_bytes=1;
    CHECK(amdt_bidi_wrap_build(f.analysis,&fonts,&o,&w)==AMDT_LIMIT && !w);
    amdt_bidi_wrap_options_init(&o); o.width=1; o.max_lines=1;
    CHECK(amdt_bidi_wrap_build(f.analysis,&fonts,&o,&w)==AMDT_LIMIT && !w);
    amdt_bidi_wrap_options_init(&o); o.max_items=1;
    CHECK(amdt_bidi_wrap_build(f.analysis,&fonts,&o,&w)==AMDT_LIMIT && !w);
    amdt_bidi_wrap_options_init(&o); o.max_glyphs=1;
    CHECK(amdt_bidi_wrap_build(f.analysis,&fonts,&o,&w)==AMDT_LIMIT && !w);
    amdt_bidi_wrap_options_init(&o); o.cancel=cancel_after; o.cancel_context=&calls;
    CHECK(amdt_bidi_wrap_build(f.analysis,&fonts,&o,&w)==AMDT_CANCELLED && !w);
    amdt_bidi_wrap_options_init(&o); o.width=0;
    CHECK(amdt_bidi_wrap_build(f.analysis,&fonts,&o,&w)==AMDT_INVALID_ARGUMENT && !w);
    release(&f);
    f=build("ABC \xe2\x80\xae אב",AMDT_BIDI_LTR);
    amdt_bidi_wrap_options_init(&o);
    CHECK(amdt_bidi_wrap_build(f.analysis,&fonts,&o,&w)==AMDT_OK && amdt_bidi_wrap_count(w)==1);
    amdt_bidi_wrap_free(w);
    release(&f);
}
/* The former search, as the oracle: every legal candidate in turn until the
 * first one that does not fit. Widths need not grow strictly (ligatures,
 * joining, kerning, marks), so equality is checked, not assumed. */
static void same_as_exhaustive_search(void)
{
    static const char *const texts[]={
        "office ffi fl affiliate AV To WA V. y, f) fi-fl offline efficient waffle",
        "سلام لا إله الكتاب المكتبة في لله محمد صلى الله عليه وسلم والعربية جميلة",
        "כתיב שָׁלוֹם עולם 123 (abc) בדיקה של שורות",
        "a\xcc\x81 e\xcc\x82\xcc\x83 i\xe2\x80\x8b\xe2\x80\x8bj \xe2\x80\x8b k\xc2\xad" "l m\xc2\xad" "n o-p-q r/s/t",
        "漢字かな交じり文、テスト。「引用」と漢字 Latin 混在 abc漢字",
        "**bold**text *it*al`code x`[link](#a)tail שלום[א](#b)ב mixed-run/of,styles",
        "एक दो तीन क्षत्रिय हिन्दी में पाठ","x 🎉🎉 \xf0\x9f\x91\xa9\xe2\x80\x8d\xf0\x9f\x92\xbb y ไทย ภาษา",
        "# AVAVAVAVAV Wa.To.Ty.VA. LTLTLTLTLT ToToToTo AWAWAWA PAPAPAPA fififififi ffiffiffi T.T.T.T.T",
        "# **AVAVAVAVAV** ***Wa.To.Ty.VA.*** *Yo.Yo.Yo.* `AVAVAV` 1.1.1.1 caf\xc3\xa9 co\xc2\xad" "op\xc2\xad" "er\xc2\xad" "a\xc3\xa7\xc3\xa3o",
        "Programa\xc3\xa7\xc3\xa3o r\xc3\xa1pida, com *\xc3\xaanfase* e **for\xc3\xa7" "a**; `c\xc3\xb3" "digo` e [um link](#a). \xc5\x81\xc3\xb3" "d\xc5\xba \xc4\xb0stanbul"};
    uint32_t t,width,lines=0,shapes=0,mine=0;
    for(t=0;t<sizeof(texts)/sizeof(texts[0]);t++) {
        fixture f=build(texts[t],AMDT_BIDI_AUTO_LTR);
        uint32_t n=(uint32_t)amdt_display_text(f.display).length;
        size_t flag_count; const unsigned char *flags=amdt_bidi_shape_boundaries(f.analysis,&flag_count);
        for(width=1;width<640;width+=width<200?7:23) {
            amdt_bidi_wrap_options o; amdt_bidi_wrapped *w=NULL; uint32_t i,start=0;
            amdt_bidi_wrap_options_init(&o); o.width=width*64u;
            OK(amdt_bidi_wrap_build(f.analysis,&fonts,&o,&w));
            mine+=amdt_bidi_wrap_statistics(w).probes;
            for(i=0;i<amdt_bidi_wrap_count(w);i++,lines++) {
                const amdt_bidi_wrapped_line *l=amdt_bidi_wrap_get(w,i);
                uint32_t at=start,best=0,found=0;
                while(at<n) {
                    uint32_t k,visible,wide; int literal=0; amdt_bidi_shaped_line *s=NULL;
                    do { at++;
                        for(literal=0,k=0;k<amdt_display_run_count(f.display);k++) {
                            const amdt_display_run *r=amdt_display_get_run(f.display,k);
                            if((r->flags&AMDT_DISPLAY_LITERAL) && at>r->offset && at<r->offset+r->length) literal=1;
                        }
                    } while(at<n && (literal || (flags[at-1]&(AMDT_U_GRAPHEME|AMDT_U_SOFT))!=(AMDT_U_GRAPHEME|AMDT_U_SOFT)));
                    visible=at<n && at>start+1 && amdt_display_text(f.display).data[at-1]==' '?at-1:at;
                    OK(amdt_bidi_shape_line(f.analysis,0,start,visible-start,&fonts,&s)); shapes++;
                    wide=amdt_bidi_shaped_width(s); amdt_bidi_shaped_line_free(s);
                    if(wide>o.width && found) break;
                    best=at; found=1;
                    if(wide>o.width) break;
                }
                if(l->offset!=start || l->length!=best-start)
                    fprintf(stderr,"text %u width %u line %u: %u+%u, oracle %u+%u\n",t,width,i,l->offset,l->length,start,best-start);
                CHECK(l->offset==start && l->length==best-start);
                start=best;
            }
            CHECK(start==n); amdt_bidi_wrap_free(w);
        }
        release(&f);
    }
    printf("  %u lines equal to the exhaustive search: %u shapes instead of %u\n",lines,mine,shapes);
}
/* Adding up measured words finds the same lines, with the same metrics, as
 * shaping them; with and without the shapes. */
static void measured_words(void)
{
    static const char *const texts[]={
        "Plain words in a paragraph, with commas; stops. And (brackets), 12 numbers 3.14 and a-hyphen well-known/slash.",
        "AVAVAV Wa To Ty. VA LT Yo, \"AV\" T.W. A V A V office ffi fl affiliate waffle AWAY. P. A, T- V- Y.",
        "# **Bold** heading *with* AV`code AV`To and [a link to](#a) some**where**else in the text of it",
        "Programa\xc3\xa7\xc3\xa3o r\xc3\xa1pida \xe2\x80\x94 com \xe2\x80\x9c" "aspas\xe2\x80\x9d, t\xc3\xa9rminos\xe2\x80\xa6 e n\xc2\xa0" "espa\xc3\xa7os \xc3\x97 \xc3\xb7 \xc2\xba",
        "line one  \nline two is longer than that\\\n1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19\\\nlast a&amp;b &lt;x&gt;",
        "mixed \xe6\xbc\xa2\xe5\xad\x97 and e\xcc\x81 marks, co\xc2\xad" "op, \xce\xb1\xce\xb2\xce\xb3 \xd0\xb0\xd0\xb1\xd0\xb2 between Latin words that go on and on",
        "latin \xd7\xa9\xd7\x9c\xd7\x95\xd7\x9d then latin again and 12 more words",
        "https://example.org/a/very/long/path/that/cannot/break?query=string&more=1 tail Donaudampfschifffahrtsgesellschaft x",
        "1234 5678 9012 3456 7890 + 1 = 2 (3) [4] 5 %", "\xc5\x81\xc3\xb3" "d\xc5\xba \xc4\xb0stanbul \xc5\x92uvre na\xc3\xafve fa\xc3\xa7" "ade"};
    amdt_bidi_words *words=amdt_bidi_words_create(4096);
    uint32_t t,k,width,i,lines=0,measured=0;
    CHECK(words);
    for(t=0;t<sizeof(texts)/sizeof(texts[0]);t++) {
        fixture f=build(texts[t],AMDT_BIDI_AUTO_LTR);
        for(width=1;width<900;width+=width<200?3:11) {
            amdt_bidi_wrapped *w[3]={NULL,NULL,NULL};
            for(k=0;k<3;k++) {
                amdt_bidi_wrap_options o; amdt_bidi_wrap_options_init(&o);
                o.width=width*64u+t; o.words=k?words:NULL; o.measure=k==2;
                OK(amdt_bidi_wrap_build(f.analysis,&fonts,&o,&w[k]));
                CHECK(amdt_bidi_wrap_count(w[k])==amdt_bidi_wrap_count(w[0]) &&
                      amdt_bidi_wrap_width(w[k])==amdt_bidi_wrap_width(w[0]) &&
                      amdt_bidi_wrap_height(w[k])==amdt_bidi_wrap_height(w[0]));
                CHECK(amdt_bidi_wrap_shaped(w[k])==(k<2 || !amdt_bidi_wrap_statistics(w[k]).measured));
                CHECK(amdt_bidi_wrap_statistics(w[k]).glyphs==amdt_bidi_wrap_statistics(w[0]).glyphs &&
                      amdt_bidi_wrap_statistics(w[k]).items==amdt_bidi_wrap_statistics(w[0]).items);
                for(i=0;i<amdt_bidi_wrap_count(w[k]);i++) {
                    amdt_bidi_wrapped_line a=*amdt_bidi_wrap_get(w[0],i),b=*amdt_bidi_wrap_get(w[k],i);
                    CHECK(k==2 || !a.shaped==!b.shaped);
                    if(a.length!=b.length || a.width!=b.width) fprintf(stderr,"text %u mode %u width %u line %u: %u+%u w %u, %u+%u w %u\n",t,k,width,i,a.offset,a.length,a.width,b.offset,b.length,b.width);
                    CHECK(a.paragraph==b.paragraph && a.offset==b.offset && a.length==b.length &&
                          a.visible_length==b.visible_length && a.y==b.y && a.width==b.width &&
                          a.ascent==b.ascent && a.descent==b.descent && a.flags==b.flags && a.base_level==b.base_level);
                }
            }
            lines+=amdt_bidi_wrap_count(w[0]); measured+=amdt_bidi_wrap_statistics(w[2]).measured;
            for(k=0;k<3;k++) amdt_bidi_wrap_free(w[k]);
        }
        release(&f);
    }
    amdt_bidi_words_free(words);
    CHECK(measured>lines/2);
    printf("  %u of %u lines measured by words, all equal to the shaped ones\n",measured,lines);
}
static uint64_t lines_hash(const amdt_bidi_wrapped *w)
{
    uint64_t h=14695981039346656037u; uint32_t i,k;
    for(i=0;i<amdt_bidi_wrap_count(w);i++) {
        const amdt_bidi_wrapped_line *l=amdt_bidi_wrap_get(w,i);
        const uint32_t v[]={l->paragraph,l->offset,l->length,l->visible_length,l->y,l->width,l->ascent,l->descent,l->flags,l->base_level};
        for(k=0;k<sizeof(v)/sizeof(v[0]);k++) h=(h^v[k])*1099511628211u;
    }
    return h;
}
/* Far more words than the table can hold. It is a memory of measures, not a
 * limit: the lines are the same without it, with the smallest one, with the
 * largest one, and with one full of the words of another text. */
static void more_words_than_places(void)
{
    enum { WORDS=20000 };
    char *text=malloc(WORDS*16u),*other=malloc(WORDS*16u);
    static const uint32_t widths[]={90,333,600,1500};
    uint32_t i,t,k,pass,n=0,m=0,lines=0,measured=0;
    fixture f,g;
    CHECK(text && other);
    for(i=0;i<WORDS;i++) { /* the number in letters makes each word distinct */
        uint32_t v=i,j; char tail[5]; for(j=0;j<4;j++) { tail[j]=(char)('a'+v%26); v/=26; } tail[4]=0;
        n+=(uint32_t)sprintf(text+n,"%s%s%s ",i%7?"":"AV",tail,i%5?"":"fi");
        m+=(uint32_t)sprintf(other+m,"%sx%s ",tail,i%3?"":"To");
    }
    text[n-1]=other[m-1]=0; f=build(text,AMDT_BIDI_AUTO_LTR); g=build(other,AMDT_BIDI_AUTO_LTR);
    for(t=0;t<sizeof(widths)/sizeof(widths[0]);t++) {
        uint64_t expected=0;
        for(k=0;k<4;k++) {
            amdt_bidi_words *words=k?amdt_bidi_words_create(k==1?1u:n):NULL;
            amdt_bidi_wrap_options o; amdt_bidi_wrapped *w=NULL;
            CHECK(!k || words);
            amdt_bidi_wrap_options_init(&o); o.width=widths[t]*64u; o.words=words; o.measure=k!=0;
            if(k==3) { OK(amdt_bidi_wrap_build(g.analysis,&fonts,&o,&w)); amdt_bidi_wrap_free(w); w=NULL; }
            for(pass=0;pass<3;pass++) { /* again, with what the pass before left */
                OK(amdt_bidi_wrap_build(f.analysis,&fonts,&o,&w));
                if(!k && !pass) { expected=lines_hash(w); lines+=amdt_bidi_wrap_count(w); }
                CHECK(lines_hash(w)==expected);
                if(k==2 && !pass) measured+=amdt_bidi_wrap_statistics(w).measured;
                amdt_bidi_wrap_free(w); w=NULL;
            }
            amdt_bidi_words_free(words);
        }
    }
    CHECK(measured==lines);
    release(&f); release(&g); free(text); free(other);
    printf("  %u distinct words, table of at most 2048: %u lines, the same in every way\n",(unsigned)WORDS,lines);
}
static void moderate_scope(void)
{
    unsigned i; char text[4001];
    fixture f;
    amdt_bidi_wrapped *w; amdt_bidi_wrap_stats s;
    for(i=0;i<1000;i++) memcpy(text+i*4,"abc ",4);
    text[4000]=0; f=build(text,AMDT_BIDI_LTR);
    w=wrap(&f,100u*64); s=amdt_bidi_wrap_statistics(w);
    CHECK(amdt_bidi_wrap_count(w)>100 && amdt_bidi_wrap_count(w)<1000);
    CHECK(s.probes<5000 && s.probe_bytes<100000 && s.items>0 && s.glyphs>0);
    validate(&f,w,100u*64,0);
    printf("  1000 words: %u lines, %u probes, %u shaped-input bytes\n",
           amdt_bidi_wrap_count(w),s.probes,s.probe_bytes);
    amdt_bidi_wrap_free(w); release(&f);
}
static void real_pixels(void)
{
    fixture f=build("[שלום](#) **مرحبا** 123 AROS Markdown (2026) שלום 456 مرحبا  \n"
                    "Texto em português com [hebraico אבג](#) e árabe سلام. "
                    "Largura variável, **negrito** e links.",AMDT_BIDI_AUTO_LTR);
    amdt_cairo_bitmap *wide=NULL,*narrow=NULL,*repeat=NULL;
    amdt_cairo_bidi_scope_stats sw,sn,sr;
    uint32_t x,y,blue=0,ink_first_right=0;
    size_t a,b;
    const unsigned char *p,*q;
    CHECK(amdt_cairo_render_bidi_scope(f.analysis,&cairo_fonts.fonts,640,240,NULL,&sw,&wide)==AMDT_OK);
    CHECK(amdt_cairo_render_bidi_scope(f.analysis,&cairo_fonts.fonts,225,240,NULL,&sn,&narrow)==AMDT_OK);
    CHECK(amdt_cairo_render_bidi_scope(f.analysis,&cairo_fonts.fonts,225,240,NULL,&sr,&repeat)==AMDT_OK);
    CHECK(sn.lines>sw.lines && sn.content_height>sw.content_height && !sn.overflow);
    CHECK(sn.lines==sr.lines && sn.content_height==sr.content_height);
    p=amdt_cairo_bitmap_data(narrow,&a); q=amdt_cairo_bitmap_data(repeat,&b);
    CHECK(p && q && a==b && !memcmp(p,q,a*240u));
    for(y=0;y<240;y++) for(x=0;x<225;x++) {
        uint32_t c;
        CHECK(amdt_cairo_bitmap_pixel(narrow,x,y,&c)==AMDT_OK && (c>>24)==255);
        if((c&255)>((c>>16)&255)+30) blue++;
        if(x>175 && y<34 && c!=0xffffffffu) ink_first_right++;
    }
    CHECK(blue>50 && ink_first_right>10);
    CHECK(amdt_cairo_bitmap_png(narrow,png_path)==AMDT_OK);
    printf("  Cairo wrap: %u -> %u lines, %u blue pixels; exact repeat raster\n",sw.lines,sn.lines,blue);
    amdt_cairo_bitmap_free(wide); amdt_cairo_bitmap_free(narrow); amdt_cairo_bitmap_free(repeat);
    release(&f);
}
int main(int argc,char **argv)
{
    unsigned groups=0;
    char path[4096];
    CHECK(argc==4); png_path=argv[3];
    CHECK(snprintf(path,sizeof(path),"%s/DejaVuSans.ttf",argv[1])>0);
    regular=load_hb(path);
    CHECK(snprintf(path,sizeof(path),"%s/DejaVuSans-Bold.ttf",argv[1])>0);
    bold=load_hb(path); cjk=load_hb(argv[2]);
    CHECK(host_fonts_load(argv[1],&cairo_fonts)==AMDT_OK);
    RUN(exact_fit_and_trimming); RUN(mixed_reflow_and_logical_copy); RUN(cjk_grapheme_code);
    RUN(mandatory_and_empty); RUN(budgets_and_cancel); RUN(same_as_exhaustive_search); RUN(measured_words); RUN(more_words_than_places); RUN(moderate_scope); RUN(real_pixels);
    host_fonts_free(&cairo_fonts);
    amdt_hb_font_free(cjk); amdt_hb_font_free(bold); amdt_hb_font_free(regular);
    printf("%u bidi line-fitting/raster groups passed\n",groups);
    return 0;
}
