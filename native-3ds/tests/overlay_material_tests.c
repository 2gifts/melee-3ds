/* The blend stage Melee appends to fighter materials, and its near misses. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../port/engine/overlay_material.h"

static unsigned tev[16][30];
static const unsigned char colors[4][4]={{0},{0},{100,100,100,255},{0}};
static const unsigned char konst[4][4]={{255,20,30,40},{0},{0},{0}};

/* Stage 0 modulates a texture by the raster colour; stage 1 is the overlay,
 * with C from konst 0 and r from register C1. */
static void reset(void){
    static const unsigned base[20]={15,8,10,15, 7,4,5,7, 0,0,0,1,0, 0,0,0,1,0,0,0};
    static const unsigned blend[20]={0,14,4,15, 7,7,7,0, 0,0,0,1,0, 0,0,0,0,0,0,0};
    memset(tev,0,sizeof(tev));
    memcpy(tev[0]+3,base,sizeof(base));memcpy(tev[1]+3,blend,sizeof(blend));
    tev[1][23]=12;
}
static int match(uint32_t*rgba){return mp_overlay_material((const unsigned(*)[30])tev,2,colors,konst,rgba);}
int main(void){
    uint32_t rgba=1;
    reset();assert(match(&rgba)&&rgba==(255u|20u<<8|30u<<16|100u<<24));
    /* Channel selectors replicate one konst component. */
    reset();tev[1][23]=28;assert(match(&rgba)==1&&(rgba&0xffffff)==0x282828);
    /* A zero ratio removes the stage without a combiner. */
    reset();tev[1][5]=15;assert(match(&rgba)&&!rgba);
    assert(!mp_overlay_material((const unsigned(*)[30])tev,1,colors,konst,&rgba));
    reset();tev[1][4]=8;assert(!match(&rgba));   /* Texture colour, not constant. */
    reset();tev[1][5]=10;assert(!match(&rgba));  /* Raster colour. */
    reset();tev[1][3]=15;assert(!match(&rgba));  /* Not a blend from previous. */
    reset();tev[1][6]=0;assert(!match(&rgba));   /* Additive light stage. */
    reset();tev[1][10]=2;assert(!match(&rgba));  /* Changes alpha. */
    reset();tev[1][13]=1;assert(!match(&rgba));  /* Scaled. */
    reset();tev[0][14]=0;assert(!match(&rgba));  /* Unclamped input. */
    reset();tev[0][20]=2;assert(!match(&rgba));  /* C1 is not a constant. */
    /* Per-channel ratios need more than one blend factor. */
    reset();tev[1][5]=14;tev[1][4]=4;assert(!match(&rgba));
    puts("Overlay material tests passed");
    return 0;
}
