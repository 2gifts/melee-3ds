/* Pokemon Stadium's Fire terrain burns in seven places, more particles than
 * anything else in the game draws at once. This can draw only some of them,
 * a little larger. Every change of terrain also makes smoke; some of that can
 * be left out too, at its usual size, since what it costs is the area it
 * covers. The game still creates and moves every one, with the same
 * random numbers, so consoles that play the same match stay in step.
 *
 * Call site: psdisp.c in tools/engine_overlays.py.
 * Tests: tools/test_stadium_fire.py. */
#ifndef MP_STADIUM_FIRE_TEST
#include "native.h"
#include <melee/gr/ground.h>
#include <melee/gr/types.h>
#include <sysdolphin/baselib/psstructs.h>
extern HSD_PSCmdList** ptclref_804D0E5C[]; /* a bank's effects, by number */
static int on_stadium(void) { return stage_info.grkind == Gr_Kind_PStadium; }
#endif

/* Draw one in this many flames and smoke puffs; 1 draws them all. */
#ifndef MP_STADIUM_FIRE_SHARE
#define MP_STADIUM_FIRE_SHARE 2
#endif
#define FEWER_FIRE_SCALE 1.25F

/* The same for the smoke of a change of terrain. */
#ifndef MP_STADIUM_SMOKE_SHARE
#define MP_STADIUM_SMOKE_SHARE 2
#endif

/* The stage's particle bank, and its flame and smoke pictures. Two short
 * effects use the smoke picture too; they have one of these kind bits set. */
enum { STAGE_BANK = 0x1E, FLAME_GROUP = 7, SMOKE_GROUP = 8, OTHER_KINDS = 0x101,
       CHANGE_SMOKE = 0x7548 }; /* grpstadium.c starts this one */

/* One of the two short effects is the smoke of a change of terrain. */
static int change_smoke(const HSD_Particle* pp)
{
    HSD_PSCmdList** effects = ptclref_804D0E5C[STAGE_BANK];
    HSD_PSCmdList* smoke = effects != NULL ? effects[CHANGE_SMOKE] : NULL;
    return smoke != NULL && pp->cmdList == smoke->cmdList;
}

/* Whether to draw this particle, one of every `share`. A particle keeps its
 * address for as long as it lives, so one that is left out never appears, and
 * one that is drawn never disappears. The multiplication spreads neighbouring
 * addresses evenly. */
static int drawn(const HSD_Particle* pp, u32 share)
{
    u32 spread = ((u32) (unsigned long) pp >> 3) * 2654435769U >> 16;
    return spread * share >> 16 == 0;
}

/* The factor for this particle's drawn size; 0 leaves it out. */
float mp_stadium_fire_scale(const HSD_Particle* pp)
{
    if (pp->bank != STAGE_BANK ||
        (pp->texGroup != FLAME_GROUP && pp->texGroup != SMOKE_GROUP) ||
        !on_stadium())
    {
        return 1.0F;
    }
    if (pp->kind & OTHER_KINDS) {
        return !change_smoke(pp) || drawn(pp, MP_STADIUM_SMOKE_SHARE) ? 1.0F : 0.0F;
    }
    if (MP_STADIUM_FIRE_SHARE == 1) {
        return 1.0F;
    }
    return drawn(pp, MP_STADIUM_FIRE_SHARE) ? FEWER_FIRE_SCALE : 0.0F;
}
