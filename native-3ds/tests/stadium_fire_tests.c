/* Which of Pokemon Stadium's flames are drawn. */
#include <assert.h>
#include <stdio.h>
typedef unsigned u32; typedef unsigned char u8;
typedef struct { u8 pad[152 - 8]; u32 kind; u8 bank, texGroup; } HSD_Particle; /* the engine's size */
_Static_assert(sizeof(HSD_Particle) == 0x98, "particle size");
static int stadium = 1; static int on_stadium(void) { return stadium; }
#include "../port/engine/stadium_fire.c"
static HSD_Particle pool[2048];
int main(void) {
    unsigned drawn = 0, run = 0, longest = 0;
    for (unsigned i = 0; i < 2048; ++i) {
        HSD_Particle* p = &pool[i]; p->bank = 30; p->texGroup = 7 + (i & 1); p->kind = i & 2 ? 0x00400402 : 0x480;
        float s = mp_stadium_fire_scale(p);
        assert(s == 1.0F || s == 0.0F || s == FEWER_FIRE_SCALE); assert(s == mp_stadium_fire_scale(p));
        assert((s == 1.0F) == (MP_STADIUM_FIRE_SHARE == 1));
        if (s != 0.0F) { ++drawn; run = 0; } else if (++run > longest) { longest = run; }
        /* Everything else is drawn as it is. */
        p->bank = 0; assert(mp_stadium_fire_scale(p) == 1.0F); p->bank = 30;
        p->texGroup = 9; assert(mp_stadium_fire_scale(p) == 1.0F); p->texGroup = 8;
        p->kind |= 0x100; assert(mp_stadium_fire_scale(p) == 1.0F); p->kind = 1; assert(mp_stadium_fire_scale(p) == 1.0F); p->kind = 0;
        stadium = 0; assert(mp_stadium_fire_scale(p) == 1.0F); stadium = 1;
    }
    unsigned share = 2048 / MP_STADIUM_FIRE_SHARE; assert(drawn > share - share / 8 && drawn <= share + share / 8);
    assert(longest <= 2 * MP_STADIUM_FIRE_SHARE);
    printf("Stadium fire: 1 in %d: %u of 2048 drawn\n", MP_STADIUM_FIRE_SHARE, drawn);
    return 0;
}
