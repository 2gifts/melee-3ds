#ifndef MP_OVERLAY_MATERIAL_H
#define MP_OVERLAY_MATERIAL_H
#include <stdint.h>

/* A final TEV stage that blends everything before it towards a constant:
 * rgb = mix(previous, C, r). Melee appends it to fighter, item and stage
 * materials for colour animations (invincibility flashes and the like) and
 * for the shade that tells two same-coloured team mates apart. The blend
 * happens after texturing, so folding it into the per-vertex colour that the
 * texture later multiplies can only darken the texture, never move it towards
 * C. The renderer applies it in a combiner stage of its own instead. */

/* One channel of a constant colour argument, or -1 when the argument is not a
 * constant. written has a bit for each register an earlier stage writes. */
static inline int mp_overlay_constant(unsigned arg,unsigned sel,unsigned channel,
        const unsigned char colors[4][4],const unsigned char konst[4][4],unsigned written){
    if(arg>=2&&arg<8){unsigned reg=arg/2;if(written&(1u<<reg))return -1;return colors[reg][arg&1?3:channel];}
    if(arg==12)return 255;
    if(arg==13)return 128;
    if(arg==15)return 0;
    if(arg!=14)return -1;
    if(sel<8)return (int)((8-sel)*255+4)/8;
    if(sel>=12&&sel<16)return konst[sel-12][channel];
    if(sel>=16&&sel<32)return konst[sel&3][(sel-16)/4];
    return -1;
}

enum {MP_OVERLAY_NONE,MP_OVERLAY_STAGE,MP_OVERLAY_COLOR};
/* Whether a stage leaves the previous alpha alone. */
static inline int mp_overlay_keeps_alpha(const unsigned*s){
    return s[7]==7&&s[8]==7&&s[9]==7&&s[10]==0&&!s[16]&&!s[17]&&!s[18]&&!s[20];
}
/* Matches an overlay in the last of n stages. MP_OVERLAY_STAGE: the stage does
 * nothing else. MP_OVERLAY_COLOR: it also computes an alpha (stage pieces fade
 * this way), which scales the texture's alpha and so stays with the vertices.
 * *rgba then holds the combiner constant (red in the low byte, r as alpha), or
 * 0 when r is zero.
 * colors[] is indexed by GXTevRegID (PREV, REG0, REG1, REG2). */
static inline int mp_overlay_material(const unsigned c[16][30],unsigned n,
        const unsigned char colors[4][4],const unsigned char konst[4][4],uint32_t*rgba){
    if(n<2||n>16)return 0;
    const unsigned*s=c[n-1],*p=c[n-2];
    /* Fields 3..6 colour a b c d, 7..10 alpha a b c d, 11..15 colour op,
     * bias, scale, clamp, output, 16..20 the same for alpha. */
    if(s[3]!=0||s[6]!=15||s[11]||s[12]||s[13]||s[15]||s[20])return 0;
    /* The combiner blends a clamped previous colour. */
    if(p[14]!=1||p[15]||p[20])return 0;
    unsigned written=0;
    for(unsigned i=0;i+1<n;++i)written|=(1u<<(c[i][15]&3))|(1u<<(c[i][20]&3));
    int color[3],ratio=-1;
    for(unsigned k=0;k<3;++k){
        color[k]=mp_overlay_constant(s[4],s[23],k,colors,konst,written);
        int r=mp_overlay_constant(s[5],s[23],k,colors,konst,written);
        /* The combiner has one blend factor for all three channels. */
        if(color[k]<0||r<0||(k&&r!=ratio))return 0;
        ratio=r;
    }
    *rgba=ratio?(uint32_t)color[0]|((uint32_t)color[1]<<8)|((uint32_t)color[2]<<16)|((uint32_t)ratio<<24):0;
    return mp_overlay_keeps_alpha(s)?MP_OVERLAY_STAGE:MP_OVERLAY_COLOR;
}
/* The coloured light Melee adds to opaque fighters and items, also after
 * texturing and before any overlay: rgb = clamp(previous + K * raster alpha).
 * Matches it in the last of n stages; *rgb holds K, red in the low byte. The
 * combiner can only read the raster alpha from the primary colour, so the
 * caller must check that the material's own alpha is that value. */
static inline int mp_overlay_light(const unsigned c[16][30],unsigned n,
        const unsigned char colors[4][4],const unsigned char konst[4][4],uint32_t*rgb){
    if(n<2||n>16)return 0;
    const unsigned*s=c[n-1],*p=c[n-2];
    if(s[2]>=6||s[3]!=15||s[5]!=11||s[6]!=0||s[11]||s[12]||s[13]||s[14]!=1||s[15]||!mp_overlay_keeps_alpha(s))return 0;
    if(p[14]!=1||p[15]||p[20])return 0;
    unsigned written=0;*rgb=0;
    for(unsigned i=0;i+1<n;++i)written|=(1u<<(c[i][15]&3))|(1u<<(c[i][20]&3));
    for(unsigned k=0;k<3;++k){
        int value=mp_overlay_constant(s[4],s[23],k,colors,konst,written);
        if(value<0)return 0;
        *rgb|=(uint32_t)value<<(8*k);
    }
    return 1;
}
#endif
