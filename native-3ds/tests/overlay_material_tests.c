/* The light and blend stages Melee appends to materials, their near misses,
 * and the combiner's result against gx.c's own TEV evaluator. */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
typedef unsigned u32;typedef unsigned char u8;
typedef struct{u8 r,g,b,a;}GXColor;
enum {GX_CC_CPREV=0,GX_CC_ZERO=15,GX_TRUE=1,GX_ALPHA0=2,GX_SRC_REG=0,GX_VA_CLR0=11};
#include "../port/engine/gx_shade.h"
#include "../port/engine/overlay_material.h"
static unsigned num_stages,tev_configuration[16][30],channel_configuration[6][6],descriptors[32],mp_gx_overlay_disable;
static int flat_shading;
static uint32_t material_overlay,material_light;static unsigned overlay_stages,overlay_alpha;
static GXColor tev_color[4],konst_color[4],material[2];
static float texel[4];
#include "overlay_reference.inc"

static unsigned tev[16][30];
static const unsigned char sample_colors[4][4]={{0},{0},{100,100,100,255},{0}};
static const unsigned char sample_konst[4][4]={{255,20,30,40},{0},{0},{0}};

/* Stage 0 modulates a texture by the raster colour; stage 1 is the overlay,
 * with C from konst 0 and r from register C1. */
static void reset(void){
    static const unsigned base[20]={15,8,10,15, 7,4,5,7, 0,0,0,1,0, 0,0,0,1,0,0,0};
    static const unsigned blend[20]={0,14,4,15, 7,7,7,0, 0,0,0,1,0, 0,0,0,0,0,0,0};
    memset(tev,0,sizeof(tev));
    memcpy(tev[0]+3,base,sizeof(base));memcpy(tev[1]+3,blend,sizeof(blend));
    tev[1][23]=12;
}
static int match(uint32_t*rgba){return mp_overlay_material((const unsigned(*)[30])tev,2,sample_colors,sample_konst,rgba);}
static int light(uint32_t*rgb){return mp_overlay_light((const unsigned(*)[30])tev,2,sample_colors,sample_konst,rgb);}
static unsigned seed=20261227;
static unsigned random_byte(void){seed=seed*1664525+1013904223;return seed>>24;}
static float unit(void){return random_byte()/255.f;}
static float clamp1(float x){return x<0?0:x>1?1:x;}
/* A lit, textured fighter material as HSD compiles it, then the stages the
 * game appends. fade: 0 none, 1 multiply the alpha, 2 replace it. */
static void build(int lit,int blend,int fade,int diffuse_alpha){
    static const unsigned texture[20]={15,8,14,15, 7,7,7,6, 0,0,0,1,0, 0,0,0,1,0,0,0};
    static const unsigned diffuse[20]={15,0,10,15, 7,0,5,7, 0,0,0,1,0, 0,0,0,1,0,0,0};
    static const unsigned glow[20]={15,14,11,0, 7,7,7,0, 0,0,0,1,0, 0,0,0,0,0,0,0};
    static const unsigned mix[20]={0,14,4,15, 7,7,7,0, 0,0,0,1,0, 0,0,0,0,0,0,0};
    memset(tev_configuration,0,sizeof(tev_configuration));num_stages=0;
    unsigned*s=tev_configuration[num_stages++];s[2]=255;memcpy(s+3,texture,sizeof(texture));s[23]=12;s[24]=0;
    s=tev_configuration[num_stages++];s[2]=4;memcpy(s+3,diffuse,sizeof(diffuse));if(!diffuse_alpha){s[8]=7;s[9]=7;s[10]=0;}
    if(lit){s=tev_configuration[num_stages++];s[2]=2;memcpy(s+3,glow,sizeof(glow));s[23]=13;}
    if(blend){s=tev_configuration[num_stages++];s[2]=255;memcpy(s+3,mix,sizeof(mix));s[23]=14;
        if(fade==1){s[8]=0;s[9]=3;s[10]=7;}else if(fade==2)s[10]=3;}
}
static void compare(const float raster[2][4]){
    float actual[4],primary[4],out[4],t[4];
    for(unsigned j=0;j<4;++j)t[j]=texel[j]=unit();
    shade(actual,raster);
    for(unsigned j=0;j<4;++j)texel[j]=1; /* The vertices see a white texture. */
    u32 before[16][30];memcpy(before,tev_configuration,sizeof(before));
    shade_material(primary,raster);assert(!memcmp(before,tev_configuration,sizeof(before)));
    for(unsigned j=0;j<3;++j){
        out[j]=clamp1(clamp1(primary[j])*t[j]+((material_light>>(8*j))&255)/255.f*primary[3]);
        float ratio=(material_overlay>>24)/255.f;
        out[j]=((material_overlay>>(8*j))&255)/255.f*ratio+out[j]*(1-ratio);
        assert(fabsf(out[j]-actual[j])<1e-4f);
    }
    assert(fabsf(primary[3]-actual[3])<1e-4f);
}
static void check_algebra(void){
    for(unsigned i=0;i<200000;++i){
        for(unsigned j=0;j<16;++j){((u8*)konst_color)[j]=random_byte();((u8*)tev_color)[j]=random_byte();}
        /* The game puts the ratio in all three channels of its register. */
        tev_color[2].g=tev_color[2].b=tev_color[2].r;
        int lit=i&1,blend=(i>>1)&1,fade=blend?(i>>2)%3:0;
        channel_configuration[GX_ALPHA0][0]=1;build(lit,blend,fade,1);overlay_select();
        assert(overlay_stages==(fade?0u:(unsigned)(lit+blend))&&overlay_alpha==(fade!=0));
        if(lit&&fade)continue; /* Only fighters and items are lit, and they never fade. */
        float raster[2][4];for(unsigned c=0;c<2;++c)for(unsigned j=0;j<4;++j)raster[c][j]=unit();
        compare((const float(*)[4])raster);
    }
    /* The material's alpha is not the light's: leave the stage where it was. */
    build(1,1,0,0);overlay_select();assert(overlay_stages==1&&!material_light);
    flat_shading=1;build(1,1,0,1);overlay_select();assert(overlay_stages==1&&!material_light);flat_shading=0;
    mp_gx_overlay_disable=1;overlay_select();assert(!overlay_stages&&!overlay_alpha&&!material_overlay&&!material_light);
}
int main(void){
    uint32_t rgba=1;
    reset();assert(match(&rgba)&&rgba==(255u|20u<<8|30u<<16|100u<<24));
    /* Channel selectors replicate one konst component. */
    reset();tev[1][23]=28;assert(match(&rgba)==1&&(rgba&0xffffff)==0x282828);
    /* A zero ratio removes the stage without a combiner. */
    reset();tev[1][5]=15;assert(match(&rgba)&&!rgba);
    assert(!mp_overlay_material((const unsigned(*)[30])tev,1,sample_colors,sample_konst,&rgba));
    reset();tev[1][4]=8;assert(!match(&rgba));   /* Texture colour, not constant. */
    reset();tev[1][5]=10;assert(!match(&rgba));  /* Raster colour. */
    reset();tev[1][3]=15;assert(!match(&rgba));  /* Not a blend from previous. */
    reset();tev[1][6]=0;assert(!match(&rgba));   /* Additive light stage. */
    reset();tev[1][10]=2;assert(match(&rgba)==MP_OVERLAY_COLOR);  /* Also changes alpha. */
    reset();tev[1][20]=1;assert(!match(&rgba));  /* Alpha to another register. */
    reset();tev[1][13]=1;assert(!match(&rgba));  /* Scaled. */
    reset();tev[0][14]=0;assert(!match(&rgba));  /* Unclamped input. */
    reset();tev[0][20]=2;assert(!match(&rgba));  /* C1 is not a constant. */
    /* Per-channel ratios need more than one blend factor. */
    reset();tev[1][5]=14;tev[1][4]=4;assert(!match(&rgba));
    /* The light stage: previous + K * raster alpha. */
    static const unsigned glow[20]={15,14,11,0, 7,7,7,0, 0,0,0,1,0, 0,0,0,0,0,0,0};
#define GLOW reset();memcpy(tev[1]+3,glow,sizeof(glow));tev[1][2]=2
    GLOW;assert(light(&rgba)&&rgba==(255u|20u<<8|30u<<16));assert(!match(&rgba));
    GLOW;tev[1][2]=255;assert(!light(&rgba));    /* No raster colour. */
    GLOW;tev[1][5]=10;assert(!light(&rgba));     /* Raster colour, not alpha. */
    GLOW;tev[1][4]=8;assert(!light(&rgba));      /* Texture, not constant. */
    GLOW;tev[1][14]=0;assert(!light(&rgba));     /* Unclamped. */
    GLOW;tev[1][11]=1;assert(!light(&rgba));     /* Subtracts. */
    GLOW;tev[1][10]=2;assert(!light(&rgba));     /* Changes alpha. */
    GLOW;tev[0][14]=0;assert(!light(&rgba));     /* Unclamped input. */
    reset();assert(!light(&rgba));
    check_algebra();
    puts("Overlay material tests passed");
    return 0;
}
