/* Pokemon Stadium's Fire terrain burns in seven places, more particles than
 * anything else in the game draws at once. This can draw only some of them,
 * a little larger. The game still creates and moves every one, with the same
 * random numbers, so consoles that play the same match stay in step.
 *
 * Call site: psdisp.c in tools/engine_overlays.py.
 * Tests: tools/test_stadium_fire.py. */
#ifndef MP_STADIUM_FIRE_TEST
#include "native.h"
#include <melee/gr/ground.h>
#include <melee/gr/types.h>
#include <sysdolphin/baselib/psstructs.h>
static int on_stadium(void) { return stage_info.grkind == Gr_Kind_PStadium; }
#endif

/* Draw one in this many flames and smoke puffs; 1 draws them all. */
#ifndef MP_STADIUM_FIRE_SHARE
#define MP_STADIUM_FIRE_SHARE 2
#endif
#define FEWER_FIRE_SCALE 1.25F

/* The stage's particle bank, and its flame and smoke pictures. Two short
 * effects use the smoke picture too; they have one of these kind bits set. */
enum { STAGE_BANK = 0x1E, FLAME_GROUP = 7, SMOKE_GROUP = 8, OTHER_KINDS = 0x101 };

/* The factor for this particle's drawn size; 0 leaves it out. */
float mp_stadium_fire_scale(const HSD_Particle* pp)
{
    if (MP_STADIUM_FIRE_SHARE == 1 || pp->bank != STAGE_BANK ||
        (pp->texGroup != FLAME_GROUP && pp->texGroup != SMOKE_GROUP) ||
        (pp->kind & OTHER_KINDS) || !on_stadium())
    {
        return 1.0F;
    }
    /* A particle keeps its address for as long as it lives, so one that is
     * left out never appears, and one that is drawn never disappears. The
     * multiplication spreads neighbouring addresses evenly. */
    u32 spread = ((u32) (unsigned long) pp >> 3) * 2654435769U >> 16;
    return spread * MP_STADIUM_FIRE_SHARE >> 16 ? 0.0F : FEWER_FIRE_SCALE;
}
