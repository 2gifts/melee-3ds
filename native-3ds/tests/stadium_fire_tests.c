/* Which of Pokemon Stadium's flames and smoke puffs are drawn. */
#include <assert.h>
#include <stdio.h>
typedef unsigned u32; typedef unsigned char u8;
typedef struct { u8* cmdList; u8 pad[152 - 16]; u32 kind; u8 bank, texGroup; } HSD_Particle; /* the engine's size */
typedef struct { u8 cmdList[1]; } HSD_PSCmdList;
static HSD_PSCmdList smoke, other; static HSD_PSCmdList* effects[0x7549]; static HSD_PSCmdList** ptclref_804D0E5C[65];
_Static_assert(sizeof(HSD_Particle) == 0x98, "particle size");
static int changing, fire_flat;
static int mp_stadium_changing(void) { return changing; } static int mp_stadium_fire_flat(void) { return fire_flat; }
static int stadium = 1; static int on_stadium(void) { return stadium; }
#include "../port/engine/stadium_fire.c"
static HSD_Particle pool[2048];
int main(void) {
    unsigned count[2] = { 0 }, run = 0, longest = 0;
    static const int share_of[2] = { MP_STADIUM_FLAME_SHARE, MP_STADIUM_SMOKE_SHARE };
    static const float size_of[2] = { FEWER_FLAMES_SCALE, LESS_SMOKE_SCALE };
    for (int smoke_puff = 0; smoke_puff < 2; ++smoke_puff) {
        int share = share_of[smoke_puff]; float want = share == 1 ? 1.0F : size_of[smoke_puff];
        run = longest = 0;
        for (unsigned i = 0; i < 2048; ++i) {
            HSD_Particle* p = &pool[i]; p->bank = 30; p->texGroup = 7 + smoke_puff; p->kind = i & 2 ? 0x00400402 : 0x480;
            float s = mp_stadium_fire_scale(p);
            assert(s == 0.0F || s == want); assert(s == mp_stadium_fire_scale(p));
            if (s != 0.0F) { ++count[smoke_puff]; run = 0; } else if (++run > longest) { longest = run; }
            /* A change leaves out the smoke, and the flames once Fire is flat. */
            changing = 1; assert(mp_stadium_fire_scale(p) == (smoke_puff ? 0.0F : s));
            fire_flat = 1; assert(mp_stadium_fire_scale(p) == 0.0F);
            stadium = 0; assert(mp_stadium_fire_scale(p) == 1.0F); stadium = 1;
            /* Everything else is drawn as it is, then too. */
            for (int k = 0; k < 2; ++k) {
                p->texGroup = 7 + smoke_puff;
                p->bank = 0; assert(mp_stadium_fire_scale(p) == 1.0F); p->bank = 30;
                p->texGroup = 9; assert(mp_stadium_fire_scale(p) == 1.0F); p->texGroup = 8;
                p->kind |= 0x100; assert(mp_stadium_fire_scale(p) == 1.0F); p->kind = 1; assert(mp_stadium_fire_scale(p) == 1.0F); p->kind = 0;
                changing = fire_flat = 0;
            }
            stadium = 0; assert(mp_stadium_fire_scale(p) == 1.0F); stadium = 1;
        }
        unsigned expected = 2048 / share; assert(count[smoke_puff] > expected - expected / 8 && count[smoke_puff] <= expected + expected / 8);
        assert(longest <= 2 * (unsigned) share);
    }
    /* The smoke of a change of terrain keeps its size; its neighbour with the same picture is all drawn. */
    unsigned puffs = 0; run = longest = 0;
    for (unsigned i = 0; i < 2048; ++i) {
        HSD_Particle* p = &pool[i]; p->bank = 30; p->texGroup = 8; p->kind = 1; p->cmdList = smoke.cmdList;
        ptclref_804D0E5C[30] = NULL; assert(mp_stadium_fire_scale(p) == 1.0F);
        ptclref_804D0E5C[30] = effects; effects[0x7548] = NULL; assert(mp_stadium_fire_scale(p) == 1.0F);
        effects[0x7548] = &smoke;
        float s = mp_stadium_fire_scale(p); assert(s == 1.0F || s == 0.0F); assert(s == mp_stadium_fire_scale(p));
        changing = fire_flat = 1; assert(s == mp_stadium_fire_scale(p)); changing = fire_flat = 0;
        if (s != 0.0F) { ++puffs; run = 0; } else if (++run > longest) { longest = run; }
        p->cmdList = other.cmdList; assert(mp_stadium_fire_scale(p) == 1.0F); p->cmdList = smoke.cmdList;
        p->bank = 0; assert(mp_stadium_fire_scale(p) == 1.0F); p->bank = 30;
        stadium = 0; assert(mp_stadium_fire_scale(p) == 1.0F); stadium = 1;
    }
    unsigned share = 2048 / MP_STADIUM_CHANGE_SHARE; assert(puffs > share - share / 8 && puffs <= share + share / 8);
    assert(longest <= 2 * MP_STADIUM_CHANGE_SHARE);
    printf("Stadium fire: of 2048, %u flames (1 in %d), %u smoke (1 in %d), %u of a change (1 in %d)\n", count[0], MP_STADIUM_FLAME_SHARE, count[1], MP_STADIUM_SMOKE_SHARE, puffs, MP_STADIUM_CHANGE_SHARE);
    return 0;
}
