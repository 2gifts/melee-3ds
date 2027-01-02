#ifndef MP_DRAW_FLAGS_H
#define MP_DRAW_FLAGS_H

/* High bits of the existing packed blend word; the low 16 bits retain GX
 * blend/logic operations. Keep the 34-word BE8 draw descriptor unchanged. */
#define MP_DRAW_RGBA6_Z24 0x10000u
#define MP_DRAW_LEFT_CAPTURE 0x20000u
/* A model that is on its way (pause_models.c). PREPARE: into the caches, not
 * drawn. DEPTH: its depth alone. FADE: blended over what is there with the
 * opacity in bits 24-31, whatever its material's own blending is. */
#define MP_DRAW_GHOST_PREPARE 0x40000u
/* With PREPARE: expected to be in the caches. Once that turns out to take long,
 * the rest is left out and counted. */
#define MP_DRAW_GHOST_CHECK 0x1000000u
#define MP_DRAW_GHOST_CHECK_SLOT 25 /* whose it is: four bits from here */
#define MP_DRAW_GHOST_DEPTH 0x80000u
#define MP_DRAW_GHOST_FADE 0xc0000u
#define MP_DRAW_GHOST 0xc0000u

/* mp_gx_still: a model that stands still (port/3ds/still_draw.h). */
#define MP_STILL_JOBS 3 /* models that can be on their way to a record at once */
enum { MP_STILL_RECORD=1, MP_STILL_RECORD_END, MP_STILL_RECORDED, MP_STILL_REPLAY, MP_STILL_CLEAR };

/* MPGPUUniforms.texgen_mode: nonzero enables renderer texgen. */
#define MP_TEXGEN_ENABLED 32u
#define MP_TEXGEN_SOURCE(mode) ((mode)&3u) /* 0 texture coordinate, 1 normal, 2 position */
#define MP_TEXGEN_3X4 4u
#define MP_TEXGEN_NORMALIZE 8u
#define MP_TEXGEN_POST 16u

#endif
