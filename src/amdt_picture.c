#include "amdt_picture.h"
#include <string.h>

int amdt_picture_fit(const amdt_pictures *p,uint32_t image,uint32_t room,uint32_t *width,uint32_t *height)
{
    uint32_t w=0,h=0;
    if(!p || !p->size || image==AMDT_NONE || !p->size(p->context,image,&w,&h) || !w || !h) return 0;
    if(room<AMDT_PICTURE_LEAST) room=AMDT_PICTURE_LEAST;
    if(room>AMDT_PICTURE_SIDE) room=AMDT_PICTURE_SIDE;
    if(w>room) { uint64_t scaled=((uint64_t)h*room+w/2u)/w; h=scaled>UINT32_MAX?UINT32_MAX:scaled?(uint32_t)scaled:1u; w=room; }
    if(h>AMDT_PICTURE_SIDE) { uint64_t scaled=(uint64_t)w*AMDT_PICTURE_SIDE/h; w=scaled?(uint32_t)scaled:1u; h=AMDT_PICTURE_SIDE; }
    *width=w; *height=h; return 1;
}

/* Nodes are in document order: what is in the image follows it. */
void amdt_picture_range(const amdt_document *d,uint32_t image,amdt_caret *start,amdt_caret *end)
{
    const amdt_node *n=amdt_get_node(d,image);
    uint32_t i,after=(uint32_t)amdt_node_count(d),up;
    *start=(amdt_caret){image,0}; *end=(amdt_caret){image,1};
    if(!n || n->first_child==AMDT_NONE) return;
    for(up=image;up!=AMDT_NONE;up=amdt_get_node(d,up)->parent)
        if(amdt_get_node(d,up)->next_sibling!=AMDT_NONE) { after=amdt_get_node(d,up)->next_sibling; break; }
    start->node=AMDT_NONE;
    for(i=image+1;i<after;++i) {
        uint32_t length=amdt_selection_length(d,i);
        if(!length) continue;
        if(start->node==AMDT_NONE) start->node=i;
        *end=(amdt_caret){i,length};
    }
    if(start->node==AMDT_NONE) start->node=image; /* no text in it after all */
}

void amdt_picture_row(const amdt_pixels *from,uint32_t width,uint32_t height,uint32_t y,uint32_t *out)
{
    uint32_t top,bottom,x,left=0;
    if(!from->width || !from->height || !width || !height || y>=height) return;
    if(width==from->width && height==from->height) {
        memcpy(out,from->pixels+(size_t)y*width,(size_t)width*sizeof(*out)); return;
    }
    top=(uint32_t)((uint64_t)y*from->height/height);
    bottom=(uint32_t)((uint64_t)(y+1)*from->height/height);
    if(bottom<=top) bottom=top+1;
    for(x=0;x<width;++x) {
        uint32_t right=(uint32_t)((uint64_t)(x+1)*from->width/width),end=right>left?right:left+1,i,j;
        const uint32_t *row=from->pixels+(size_t)top*from->width;
        if(end-left==1 && bottom-top==1) out[x]=row[left];
        else {
            uint64_t a=0,r=0,g=0,b=0;
            uint32_t n=(end-left)*(bottom-top),half=n/2;
            for(j=top;j<bottom;++j,row+=from->width) for(i=left;i<end;++i) {
                uint32_t c=row[i];
                a+=c>>24; r+=c>>16&255u; g+=c>>8&255u; b+=c&255u;
            }
            out[x]=(uint32_t)((a+half)/n)<<24|(uint32_t)((r+half)/n)<<16|(uint32_t)((g+half)/n)<<8|(uint32_t)((b+half)/n);
        }
        left=right;
    }
}

static uint32_t be16(const unsigned char *p) { return (uint32_t)p[0]<<8|p[1]; }
static uint32_t le16(const unsigned char *p) { return (uint32_t)p[1]<<8|p[0]; }
static uint32_t be32(const unsigned char *p) { return be16(p)<<16|be16(p+2); }
static uint32_t le32(const unsigned char *p) { return le16(p+2)<<16|le16(p); }

int amdt_picture_peek(const unsigned char *p,size_t n,uint32_t *width,uint32_t *height)
{
    static const unsigned char png[]={0x89,'P','N','G',13,10,26,10};
    size_t i;
    *width=*height=0;
    if(n>=24 && !memcmp(p,png,8) && !memcmp(p+12,"IHDR",4)) { *width=be32(p+16); *height=be32(p+20); }
    else if(n>=10 && (!memcmp(p,"GIF87a",6) || !memcmp(p,"GIF89a",6))) { *width=le16(p+6); *height=le16(p+8); }
    else if(n>=26 && p[0]=='B' && p[1]=='M') {
        if(le32(p+14)==12) { *width=le16(p+18); *height=le16(p+20); }
        else {
            *width=le32(p+18); *height=le32(p+22);
            if(*height>0x7fffffffu) *height=0u-*height; /* rows from the top */
        }
    } else if(n>=12 && !memcmp(p,"FORM",4) && (!memcmp(p+8,"ILBM",4) || !memcmp(p+8,"PBM ",4))) {
        for(i=12;n-i>=8;) {
            uint32_t size=be32(p+i+4);
            if(!memcmp(p+i,"BMHD",4)) { if(n-i>=12) { *width=be16(p+i+8); *height=be16(p+i+10); } break; }
            if(size>=n-i-8) break;
            i+=8+(size_t)size+(size&1u);
            if(i>n) break;
        }
    } else if(n>=4 && p[0]==0xff && p[1]==0xd8) {
        for(i=2;n-i>=9 && p[i]==0xff;) {
            unsigned m=p[i+1];
            if(m==0xff) { ++i; continue; }
            if(m>=0xc0 && m<=0xcf && m!=0xc4 && m!=0xc8 && m!=0xcc) { *height=be16(p+i+5); *width=be16(p+i+7); break; }
            if(be16(p+i+2)<2 || be16(p+i+2)+2u>n-i) break;
            i+=2+be16(p+i+2);
        }
    }
    return *width && *height;
}
