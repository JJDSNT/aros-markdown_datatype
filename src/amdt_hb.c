#include "amdt_hb.h"

#include <hb.h>
#include <hb-ot.h>

#include <limits.h>
#include <stdlib.h>

#define FONT_LIMIT (64u * 1024u * 1024u)
#define RUN_LIMIT AMDT_SPAN_LIMIT

struct amdt_hb_font {
    hb_font_t *font;
    uint32_t ascent, descent;
    uint16_t advances[AMDT_HB_ADVANCES];
};

/* The semantic model also validates UTF-8. The standalone run API validates
 * independently because its caller may supply any byte sequence. */
static int valid_utf8(const unsigned char *p, size_t n)
{
    size_t i = 0, j, len;
    uint32_t c, cp;
    while (i < n) {
        c = p[i];
        if (c < 0x80) { ++i; continue; }
        if (c >= 0xc2 && c <= 0xdf) { len = 2; cp = c & 31u; }
        else if (c >= 0xe0 && c <= 0xef) { len = 3; cp = c & 15u; }
        else if (c >= 0xf0 && c <= 0xf4) { len = 4; cp = c & 7u; }
        else return 0;
        if (len > n-i) return 0;
        for (j=1; j<len; ++j) {
            c=p[i+j];
            if ((c&0xc0u)!=0x80u) return 0;
            cp=(cp<<6)|(c&63u);
        }
        if ((len==3 && cp<0x800) || (len==4 && cp<0x10000) ||
            (cp>=0xd800 && cp<=0xdfff) || cp>0x10ffff) return 0;
        i+=len;
    }
    return 1;
}

static amdt_status sized(hb_face_t *face, uint32_t pixel_size, amdt_hb_font **out);

amdt_status amdt_hb_font_create(const void *bytes, size_t length, uint32_t face_index,
                                uint32_t pixel_size, amdt_hb_font **out)
{
    amdt_status status=AMDT_INVALID_ARGUMENT;
    hb_blob_t *blob=NULL;
    hb_face_t *face=NULL;
    if (!out) return AMDT_INVALID_ARGUMENT;
    *out=NULL;
    if (!bytes || !length || !pixel_size || pixel_size>512) return AMDT_INVALID_ARGUMENT;
    if (length>FONT_LIMIT || length>UINT_MAX) return AMDT_LIMIT;
    blob=hb_blob_create((const char *)bytes,(unsigned)length,HB_MEMORY_MODE_DUPLICATE,NULL,NULL);
    if (hb_blob_get_length(blob)!=length) { status=AMDT_OUT_OF_MEMORY; goto done; }
    if (face_index>=hb_face_count(blob)) goto done;
    face=hb_face_create(blob,face_index);
    if (!hb_face_get_glyph_count(face) || !hb_face_get_upem(face)) goto done;
    status=sized(face,pixel_size,out);
done:
    if (face) hb_face_destroy(face);
    if (blob) hb_blob_destroy(blob);
    return status;
}

amdt_status amdt_hb_font_derive(const amdt_hb_font *base, uint32_t pixel_size, amdt_hb_font **out)
{
    if (!out) return AMDT_INVALID_ARGUMENT;
    *out=NULL;
    if (!base || !pixel_size || pixel_size>512) return AMDT_INVALID_ARGUMENT;
    return sized(hb_font_get_face(base->font),pixel_size,out);
}

int amdt_hb_font_has(const amdt_hb_font *font, uint32_t codepoint)
{
    hb_codepoint_t glyph;
    return font && hb_font_get_nominal_glyph(font->font,codepoint,&glyph);
}

/* A font of the face at that size; the face is referenced, not copied. */
static amdt_status sized(hb_face_t *face, uint32_t pixel_size, amdt_hb_font **out)
{
    amdt_status status=AMDT_INVALID_ARGUMENT;
    hb_font_t *font;
    hb_font_extents_t ext;
    amdt_hb_font *result=NULL;
    uint32_t i;
    int scale;
    font=hb_font_create(face);
    if (font==hb_font_get_empty()) { status=AMDT_OUT_OF_MEMORY; goto done; }
    hb_ot_font_set_funcs(font);
    scale=(int)(pixel_size*64u);
    hb_font_set_scale(font,scale,scale);
    hb_font_set_ppem(font,pixel_size,pixel_size);
    hb_font_make_immutable(font);
    if (!hb_font_get_h_extents(font,&ext) || ext.ascender<0 || ext.descender>0 ||
        ext.descender==INT32_MIN || (!ext.ascender && !ext.descender)) goto done;
    result=calloc(1,sizeof(*result));
    if (!result) { status=AMDT_OUT_OF_MEMORY; goto done; }
    result->font=font; font=NULL;
    result->ascent=(uint32_t)ext.ascender; result->descent=(uint32_t)(-ext.descender);
    for (i=0x20; i<AMDT_HB_ADVANCES; ++i) {
        hb_codepoint_t glyph;
        hb_position_t advance;
        if ((i>=0x7f && i<0xa0) || i==0xad || !hb_font_get_nominal_glyph(result->font,i,&glyph)) continue;
        advance=hb_font_get_glyph_h_advance(result->font,glyph);
        if (advance>0 && advance<=UINT16_MAX) result->advances[i]=(uint16_t)advance;
    }
    *out=result;
    status=AMDT_OK;
done:
    if (font) hb_font_destroy(font);
    return status;
}

void amdt_hb_font_free(amdt_hb_font *font)
{
    if (!font) return;
    hb_font_destroy(font->font);
    free(font);
}

amdt_status amdt_hb_font_metrics(const amdt_hb_font *font,uint32_t *ascent,uint32_t *descent)
{
    if(!font || !ascent || !descent) return AMDT_INVALID_ARGUMENT;
    *ascent=font->ascent; *descent=font->descent; return AMDT_OK;
}

const uint16_t *amdt_hb_font_advances(const amdt_hb_font *font) { return font?font->advances:NULL; }

void amdt_hb_run_free(amdt_hb_run *run)
{
    if (!run) return;
    free(run->glyphs);
    free(run);
}

amdt_status amdt_hb_run_repeat(const amdt_hb_run *unit,const uint32_t *clusters,uint32_t count,
                               uint32_t advance,amdt_hb_direction direction,amdt_hb_run **out)
{
    amdt_hb_run *run;
    uint32_t i;
    if(!out) return AMDT_INVALID_ARGUMENT;
    *out=NULL;
    if(!unit || unit->count!=1 || !clusters || !count || advance>INT32_MAX) return AMDT_INVALID_ARGUMENT;
    if((uint64_t)count*sizeof(*run->glyphs)>SIZE_MAX) return AMDT_OUT_OF_MEMORY;
    run=calloc(1,sizeof(*run));
    if(!run) return AMDT_OUT_OF_MEMORY;
    run->glyphs=malloc((size_t)count*sizeof(*run->glyphs));
    if(!run->glyphs) { free(run); return AMDT_OUT_OF_MEMORY; }
    run->count=count; run->ascent=unit->ascent; run->descent=unit->descent; run->direction=direction;
    for(i=0;i<count;i++) {
        run->glyphs[i]=unit->glyphs[0];
        run->glyphs[i].cluster=clusters[i]; run->glyphs[i].x_advance=(int32_t)advance;
    }
    run->x_advance=(int64_t)advance*count;
    *out=run; return AMDT_OK;
}

static amdt_status shape_range(const amdt_hb_font *font,const char *s,size_t context_length,
                               size_t offset,size_t n,amdt_hb_direction direction,
                               hb_script_t script,int contextual,amdt_hb_run **out)
{
    hb_buffer_t *buf;
    hb_direction_t dir;
    hb_glyph_info_t *info;
    hb_glyph_position_t *pos;
    amdt_hb_run *run=NULL;
    amdt_status status=AMDT_INVALID_ARGUMENT;
    unsigned i,count,positions;
    if (!out) return AMDT_INVALID_ARGUMENT;
    *out=NULL;
    if (!font || (!s && context_length) || (direction!=AMDT_HB_AUTO && direction!=AMDT_HB_LTR &&
        direction!=AMDT_HB_RTL)) return AMDT_INVALID_ARGUMENT;
    if (context_length>RUN_LIMIT || context_length>INT_MAX) return AMDT_LIMIT;
    if (offset>context_length || n>context_length-offset) return AMDT_INVALID_ARGUMENT;
    if (!valid_utf8((const unsigned char *)s,context_length)) return AMDT_INVALID_UTF8;
    if ((offset<context_length && ((unsigned char)s[offset]&0xc0u)==0x80u) ||
        (offset+n<context_length && ((unsigned char)s[offset+n]&0xc0u)==0x80u))
        return AMDT_INVALID_ARGUMENT;
    buf=hb_buffer_create();
    if (!hb_buffer_allocation_successful(buf)) { status=AMDT_OUT_OF_MEMORY; goto done; }
    hb_buffer_set_cluster_level(buf,HB_BUFFER_CLUSTER_LEVEL_MONOTONE_GRAPHEMES);
    if (direction!=AMDT_HB_AUTO)
        hb_buffer_set_direction(buf,direction==AMDT_HB_LTR ? HB_DIRECTION_LTR : HB_DIRECTION_RTL);
    if (contextual) {
        hb_buffer_flags_t flags=HB_BUFFER_FLAG_DEFAULT;
        if (!offset) flags=(hb_buffer_flags_t)(flags|HB_BUFFER_FLAG_BOT);
        if (offset+n==context_length) flags=(hb_buffer_flags_t)(flags|HB_BUFFER_FLAG_EOT);
        hb_buffer_set_flags(buf,flags);
        hb_buffer_set_script(buf,script);
    }
    if (n) hb_buffer_add_utf8(buf,s,(int)context_length,(unsigned)offset,(int)n);
    /* Avoid the host process's default locale; caller language tailoring is
     * deliberately not implemented at this checkpoint. */
    hb_buffer_set_language(buf,hb_language_from_string("und",-1));
    hb_buffer_guess_segment_properties(buf);
    dir=hb_buffer_get_direction(buf);
    if (dir==HB_DIRECTION_INVALID && !n) dir=HB_DIRECTION_LTR;
    if (dir!=HB_DIRECTION_LTR && dir!=HB_DIRECTION_RTL) goto done;
    hb_shape(font->font,buf,NULL,0);
    if (!hb_buffer_allocation_successful(buf)) { status=AMDT_OUT_OF_MEMORY; goto done; }
    info=hb_buffer_get_glyph_infos(buf,&count);
    pos=hb_buffer_get_glyph_positions(buf,&positions);
    if (!hb_buffer_allocation_successful(buf)) { status=AMDT_OUT_OF_MEMORY; goto done; }
    if (count!=positions || (count && (!info || !pos))) goto done;
    run=calloc(1,sizeof(*run));
    if (!run) { status=AMDT_OUT_OF_MEMORY; goto done; }
    if (count) {
        if ((uint64_t)count*sizeof(*run->glyphs)>SIZE_MAX) { status=AMDT_OUT_OF_MEMORY; goto done; }
        run->glyphs=malloc((size_t)count*sizeof(*run->glyphs));
        if (!run->glyphs) { status=AMDT_OUT_OF_MEMORY; goto done; }
    }
    run->count=count; run->ascent=font->ascent; run->descent=font->descent;
    run->direction=dir==HB_DIRECTION_RTL ? AMDT_HB_RTL : AMDT_HB_LTR;
    for (i=0; i<count; ++i) {
        amdt_hb_glyph *g=&run->glyphs[i];
        if (info[i].cluster<offset || info[i].cluster>=offset+n || ((unsigned char)s[info[i].cluster]&0xc0u)==0x80u ||
            (i && (dir==HB_DIRECTION_LTR ? info[i].cluster<info[i-1].cluster :
                                            info[i].cluster>info[i-1].cluster))) goto done;
        g->glyph=info[i].codepoint; g->cluster=(uint32_t)(info[i].cluster-offset);
        g->x_advance=pos[i].x_advance; g->y_advance=pos[i].y_advance;
        g->x_offset=pos[i].x_offset; g->y_offset=pos[i].y_offset;
        g->flags=hb_glyph_info_get_glyph_flags(&info[i])&HB_GLYPH_FLAG_UNSAFE_TO_BREAK
               ? AMDT_HB_UNSAFE_BREAK : 0;
        run->x_advance+=g->x_advance;
        if (!g->glyph) ++run->missing;
    }
    *out=run; run=NULL; status=AMDT_OK;
done:
    amdt_hb_run_free(run);
    hb_buffer_destroy(buf);
    return status;
}

amdt_status amdt_hb_shape(const amdt_hb_font *font,const char *s,size_t n,
                          amdt_hb_direction direction,amdt_hb_run **out)
{
    return shape_range(font,s,n,0,n,direction,HB_SCRIPT_INVALID,0,out);
}

amdt_status amdt_hb_shape_range(const amdt_hb_font *font,const char *s,size_t context_length,
                                uint32_t offset,uint32_t length,amdt_hb_direction direction,
                                uint32_t script_tag,amdt_hb_run **out)
{
    hb_script_t script=hb_script_from_iso15924_tag((hb_tag_t)script_tag);
    if(!out) return AMDT_INVALID_ARGUMENT;
    *out=NULL;
    if(!s || !length || (direction!=AMDT_HB_LTR && direction!=AMDT_HB_RTL) ||
       script==HB_SCRIPT_INVALID || script==HB_SCRIPT_UNKNOWN) return AMDT_INVALID_ARGUMENT;
    return shape_range(font,s,context_length,offset,length,direction,script,1,out);
}

/* Conservative single-script LTR layout profile. This is not bidi
 * itemization: ambiguous directional controls and mixed scripts fail. */
static int ltr_span(const char *s, size_t n,hb_script_t *detected)
{
    hb_unicode_funcs_t *unicode=hb_unicode_funcs_get_default();
    hb_script_t script=HB_SCRIPT_INVALID;
    size_t i=0;
    /* Caller has validated UTF-8 before script inspection. */
    while (i<n) {
        const unsigned char *p=(const unsigned char *)s+i;
        uint32_t cp=p[0];
        unsigned len=1,j;
        hb_script_t current;
        if (cp>=0xc0 && cp<0xe0) { len=2; cp&=31u; }
        else if (cp>=0xe0 && cp<0xf0) { len=3; cp&=15u; }
        else if (cp>=0xf0) { len=4; cp&=7u; }
        for (j=1;j<len;++j) cp=(cp<<6)|(p[j]&63u);
        i+=len;
        if (cp==0x061c || cp==0x200e || cp==0x200f ||
            (cp>=0x202a && cp<=0x202e) || (cp>=0x2066 && cp<=0x2069))
            return 0;
        current=hb_unicode_script(unicode,cp);
        if (current==HB_SCRIPT_COMMON || current==HB_SCRIPT_INHERITED) continue;
        if (current==HB_SCRIPT_UNKNOWN ||
            hb_script_get_horizontal_direction(current)!=HB_DIRECTION_LTR) return 0;
        if (script!=HB_SCRIPT_INVALID && script!=current) return 0;
        script=current;
    }
    if(detected) *detected=script;
    return 1;
}

int amdt_hb_single_ltr_span(const char *s,size_t n)
{
    return s && n && n<=RUN_LIMIT && valid_utf8((const unsigned char *)s,n) &&
           ltr_span(s,n,NULL);
}

int amdt_hb_cjk_span(const char *s,size_t n)
{
    hb_script_t script=HB_SCRIPT_INVALID;
    if(!s || !n || n>RUN_LIMIT || !valid_utf8((const unsigned char *)s,n) ||
       !ltr_span(s,n,&script)) return 0;
    return script==HB_SCRIPT_HAN || script==HB_SCRIPT_HIRAGANA ||
           script==HB_SCRIPT_KATAKANA;
}

amdt_status amdt_hb_shape_ltr_span(const amdt_hb_font *font,const char *s,size_t n,amdt_hb_run **out)
{
    amdt_status status;
    size_t i;
    if(!out) return AMDT_INVALID_ARGUMENT;
    *out=NULL;
    if(!font || !s || !n) return AMDT_INVALID_ARGUMENT;
    if(n>RUN_LIMIT) return AMDT_LIMIT;
    if(!valid_utf8((const unsigned char *)s,n)) return AMDT_INVALID_UTF8;
    if(!ltr_span(s,n,NULL)) return AMDT_RENDER_ERROR;
    for(i=0;i<n;++i) if(s[i]=='\t' || s[i]=='\r' || s[i]=='\n') return AMDT_RENDER_ERROR;
    status=amdt_hb_shape(font,s,n,AMDT_HB_AUTO,out);
    if(status!=AMDT_OK) return status;
    if((*out)->direction!=AMDT_HB_LTR || (*out)->x_advance<0 || (*out)->x_advance>UINT32_MAX) {
        amdt_hb_run_free(*out); *out=NULL; return AMDT_RENDER_ERROR;
    }
    return AMDT_OK;
}

int amdt_hb_measure(void *context, const char *s, size_t n,
                    amdt_style style, amdt_metrics *m)
{
    amdt_hb_measure_context *c=context;
    amdt_hb_run *run=NULL;
    int ok=0;
    if(!c || !c->select || !m) return 0;
    if(amdt_hb_shape_ltr_span(c->select(c->context,style),s,n,&run)!=AMDT_OK) return 0;
    if(!run->missing) {
        m->bytes=n; m->advance=(uint32_t)run->x_advance;
        m->ascent=run->ascent; m->descent=run->descent; ok=1;
    }
    amdt_hb_run_free(run);
    return ok;
}
