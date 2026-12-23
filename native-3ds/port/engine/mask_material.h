#ifndef MP_MASK_MATERIAL_H
#define MP_MASK_MATERIAL_H
#include "cursor_material.h"
/* One texture whose alpha selects between two constant alphas (an HSD TObj
 * with its own alpha TEV):
 *   rgb   = K * T.rgb
 *   alpha = F * min(1, 2 * mix(A, B, T.a))
 * with A a register, B a konst alpha and F the material alpha.
 * No raster colour is read. With A=0, B=1 this is the usual texture alpha;
 * with A=1, B=0 it is the inverse, which a texture times a vertex colour
 * cannot express. The character select's doors draw both halves of one image
 * this way, so the lower left half was invisible; the doubling closes the
 * seam, where the image's alpha is half. Match the algebra, not an
 * image or menu. */
static inline int mp_mask_material(const unsigned c[16][30],unsigned n){
    /* Fields 3..22 */
    static const unsigned expected[2][20]={
        {15,15,15,15,2,6,4,7,0,0,0,0,0,0,0,1,1,0,0,0},
        {15,14,8,15,7,1,0,7,0,0,0,1,0,0,0,0,1,0,0,0}};
    if(n!=2||c[0][0]>=8||c[0][1]>=8||c[1][0]!=c[0][0]||c[1][1]!=c[0][1]||c[0][2]!=255||c[1][2]!=255)return 0;
    for(unsigned i=0;i<2;++i)for(unsigned j=0;j<20;++j)if(c[i][3+j]!=expected[i][j])return 0;
    unsigned rgb=c[1][23],alpha=c[0][24];
    return rgb<32&&(rgb<8||rgb>=12)&&alpha<32&&(alpha<8||alpha>=16);
}
/* The colours at texture alpha 0 (low, the primary colour) and 1 (tint, the
 * combiner constant), before doubling, and F, applied after the clamp.
 * colors[] is indexed by GXTevRegID (PREV, REG0, REG1, REG2). */
static inline void mp_mask_parameters(const unsigned c[16][30],const unsigned char colors[4][4],const unsigned char konst[4][4],float low[4],MPTextureLayer*layer){
    float high[4];
    for(unsigned j=0;j<3;++j)low[j]=high[j]=mp_cursor_konst(c[1][23],j,konst);
    low[3]=colors[2][3]/255.f;high[3]=mp_cursor_konst(c[0][24],3,konst);
    layer->mode=MP_FRAGMENT_MASK;layer->alpha=colors[1][3];layer->tint=0;
    for(unsigned j=0;j<4;++j)layer->tint|=(unsigned)(high[j]*255.f+.5f)<<(8*j);
}
#endif
