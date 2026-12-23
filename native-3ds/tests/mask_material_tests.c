#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
typedef unsigned u32;typedef unsigned char u8;
typedef struct{u8 r,g,b,a;}GXColor;
#include "../port/engine/gx_shade.h"
#include "../port/engine/shield_material.h"
#include "../port/engine/mask_material.h"
#include "mask_programs.inc"
static unsigned num_stages=2,tev_configuration[16][30];
static GXColor tev_color[4],konst_color[4];
static float reference_textures[8][4],*reference_texture;
#include "mask_reference.inc"
static unsigned seed=20261223;
static unsigned random_byte(void){seed=seed*1664525+1013904223;return seed>>24;}
static float worst;static unsigned comparisons;
/* The renderer's combiner against gx.c's own TEV evaluator, for one texel. */
static void compare(unsigned map){
    float raster[2][4]={{0}},actual[4],low[4];MPTextureLayer layer={0};shade(actual,raster);
    mp_mask_parameters(tev_configuration,(const u8(*)[4])tev_color,(const u8(*)[4])konst_color,low,&layer);
    assert(layer.mode==MP_FRAGMENT_MASK&&mp_fragment_one_texture(layer.mode));
    const float*t=reference_textures[map];
    for(unsigned j=0;j<4;++j){
        float high=((layer.tint>>(8*j))&255)/255.f;
        float mixed=2*(high*t[3]+low[3]*(1-t[3]));
        float expected=j<3?t[j]*high:(mixed<1?mixed:1)*(layer.alpha/255.f),error=fabsf(expected-actual[j]);
        if(error>worst)worst=error;
        assert(error<=1.f/255.f);++comparisons;
    }
}
int main(void){
    unsigned rejected=0;
    for(unsigned half=0;half<2;++half){
        memcpy(tev_configuration,captured[half],sizeof(captured[half]));
        memcpy(tev_color,captured_colors[half],sizeof(tev_color));memcpy(konst_color,captured_konst[half],sizeof(konst_color));
        assert(mp_mask_material(tev_configuration,2));
        assert(!mp_mask_material(tev_configuration,1)&&!mp_mask_material(tev_configuration,3));
        assert(!mp_cursor_material(tev_configuration,2)&&!mp_layered_material(tev_configuration,2)&&!mp_shield_material(tev_configuration,2));
        /* The two halves show opposite parts of the same mask. */
        float low[4];MPTextureLayer layer={0};mp_mask_parameters(tev_configuration,(const u8(*)[4])tev_color,(const u8(*)[4])konst_color,low,&layer);
        assert(low[3]==half&&(layer.tint>>24)==(half?0u:255u)&&layer.alpha==254);
        for(unsigned a=0;a<256;++a){for(unsigned j=0;j<3;++j)reference_textures[tev_configuration[0][1]][j]=random_byte()/255.f;
            reference_textures[tev_configuration[0][1]][3]=a/255.f;compare(tev_configuration[0][1]);}
        /* Any one changed coordinate, map, channel, input, op, output or swap. */
        for(unsigned stage=0;stage<2;++stage)for(unsigned field=0;field<=22;++field){
            unsigned saved=tev_configuration[stage][field];tev_configuration[stage][field]^=1;
            assert(!mp_mask_material(tev_configuration,2));++rejected;tev_configuration[stage][field]=saved;
        }
        /* Konst selectors that select nothing (12..15 have no alpha form). */
        for(unsigned sel=8;sel<16;++sel){tev_configuration[0][24]=sel;assert(!mp_mask_material(tev_configuration,2));++rejected;}
        tev_configuration[0][24]=captured[half][0][24];
        for(unsigned sel=8;sel<12;++sel){tev_configuration[1][23]=sel;assert(!mp_mask_material(tev_configuration,2));++rejected;}
        tev_configuration[1][23]=captured[half][1][23];
    }
    for(unsigned i=0;i<2;++i)assert(!mp_mask_material(captured_shield[i],4)&&!mp_mask_material(captured_shield[i],2));
    assert(!mp_mask_material(captured_cursor,2));
    for(unsigned i=0;i<200000;++i){
        for(unsigned j=0;j<16;++j){((u8*)konst_color)[j]=random_byte();((u8*)tev_color)[j]=random_byte();}
        unsigned rgb,alpha,map=i%8;do rgb=random_byte()%32;while(rgb>=8&&rgb<12);do alpha=random_byte()%32;while(alpha>=8&&alpha<16);
        tev_configuration[1][23]=rgb;tev_configuration[0][24]=alpha;tev_configuration[0][1]=tev_configuration[1][1]=map;
        assert(mp_mask_material(tev_configuration,2));
        for(unsigned j=0;j<4;++j)reference_textures[map][j]=random_byte()/255.f;
        compare(map);
    }
    printf("Mask material: %u component comparisons against the original TEV evaluator, %u altered programs rejected; max 8-bit constant error %.6f\n",comparisons,rejected,worst);
    return 0;
}
