#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
typedef unsigned u32;typedef unsigned char u8;
typedef struct{u8 r,g,b,a;}GXColor;
#include "../port/engine/gx_shade.h"
#include "../port/engine/shield_material.h"
#include "../port/engine/mask_material.h"
#include "../port/engine/decal_material.h"
#include "decal_programs.inc"
static unsigned num_stages=2,tev_configuration[16][30];
static GXColor tev_color[4],konst_color[4];
static float reference_textures[8][4],*reference_texture;
#include "decal_reference.inc"
static unsigned seed=20261227;
static unsigned random_byte(void){seed=seed*1664525+1013904223;return seed>>24;}
int main(void){
    unsigned rejected=0,comparisons=0;float worst=0;
    memcpy(tev_configuration,captured,sizeof(captured));
    assert(mp_decal_material(tev_configuration,2));
    assert(!mp_decal_material(tev_configuration,1)&&!mp_decal_material(tev_configuration,3));
    /* Any one changed channel, input, op, bias, scale, clamp, output or swap. */
    for(unsigned stage=0;stage<2;++stage)for(unsigned field=2;field<=22;++field){
        unsigned saved=tev_configuration[stage][field];tev_configuration[stage][field]^=1;
        assert(!mp_decal_material(tev_configuration,2));++rejected;tev_configuration[stage][field]=saved;
    }
    /* One map for both stages, or none. */
    for(unsigned map=0;map<256;map+=255){tev_configuration[1][1]=map;assert(!mp_decal_material(tev_configuration,2));++rejected;}
    tev_configuration[1][1]=captured[1][1];
    /* No matcher accepts another's program. */
    assert(!mp_layered_material(tev_configuration,2)&&!mp_shield_material(tev_configuration,2));
    assert(!mp_cursor_material(tev_configuration,2)&&!mp_mask_material(tev_configuration,2));
    assert(!mp_decal_material(captured_cursor,2));
    for(unsigned i=0;i<2;++i)assert(!mp_decal_material(captured_mask[i],2)&&!mp_decal_material(captured_shield[i],4)&&!mp_decal_material(captured_shield[i],2));
    /* The renderer's combiner against gx.c's own TEV evaluator. Registers and
     * konst colours vary too: the program must not read them. */
    for(unsigned i=0;i<200000;++i){
        for(unsigned j=0;j<16;++j){((u8*)konst_color)[j]=random_byte();((u8*)tev_color)[j]=random_byte();}
        unsigned t0=i%8,t1=(t0+1+random_byte()%7)%8;tev_configuration[0][1]=t0;tev_configuration[1][1]=t1;
        assert(mp_decal_material(tev_configuration,2));
        float raster[2][4],actual[4];
        for(unsigned j=0;j<4;++j){reference_textures[t0][j]=random_byte()/255.f;reference_textures[t1][j]=random_byte()/255.f;
            raster[0][j]=random_byte()/255.f;raster[1][j]=random_byte()/255.f;}
        /* Fully clear and fully opaque decal texels, the common case. */
        if(i%4<2)reference_textures[t1][3]=i%4;
        shade(actual,raster);
        float cover=reference_textures[t1][3];
        for(unsigned j=0;j<4;++j){
            float expected=j==3?raster[0][3]:reference_textures[t1][j]*cover+reference_textures[t0][j]*raster[0][j]*(1-cover);
            float error=fabsf(expected-actual[j]);if(error>worst)worst=error;
            assert(error<=1.e-5f);++comparisons;
        }
    }
    printf("Decal material: %u component comparisons against the original TEV evaluator, %u altered programs rejected; max error %.7f\n",comparisons,rejected,worst);
    return 0;
}
