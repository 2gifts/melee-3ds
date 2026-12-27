#ifndef MP_DECAL_MATERIAL_H
#define MP_DECAL_MATERIAL_H
#include "layered_material.h"
/* A vertex-coloured base texture with a second texture alpha-blended over it
 * (HSD colormap MODULATE, then ALPHA_MASK on the second TObj):
 *   rgb   = mix(T0 * raster, T1, T1.a)
 *   alpha = raster alpha
 * Pokemon Stadium's floor draws its Poke Ball this way, over the grass; with
 * one texture per material only the grass was drawn. Icicle Mountain and
 * Princess Peach's Castle have such decals too. Match the algebra, not an
 * image or stage. */
static inline int mp_decal_material(const unsigned c[16][30],unsigned n){
    /* Fields 2..22, as the decomp's TEV compiler emits them
     * (tests/fixtures/decal-material.json). */
    static const unsigned expected[2][21]={
        {4,15,10,8,15,7,7,7,7,0,0,0,1,0,0,0,0,0,0,0,0},
        {4,0,8,9,15,7,7,7,5,0,0,0,1,0,0,0,0,1,0,0,0}};
    if(n!=2||c[0][0]>=8||c[1][0]>=8||c[0][1]>=8||c[1][1]>=8||c[0][1]==c[1][1])return 0;
    for(unsigned i=0;i<2;++i)for(unsigned j=0;j<21;++j)if(c[i][2+j]!=expected[i][j])return 0;
    return 1;
}
#endif
