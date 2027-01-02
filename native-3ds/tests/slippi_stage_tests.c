/* The random first stage of an online session (port/3ds/slippi/
 * slippi_stage_pool.h). Run by tools/test_slippi_stage.py. */
#include "../port/3ds/slippi/slippi_stage_pool.h"
#include <assert.h>
#include <stdio.h>

static const uint8_t legal[] = {0x2, 0x3, 0x8, 0x1C, 0x1F, 0x20};
enum { LEGAL = sizeof legal };
#define NEW_SAVE (slippi_stage_bit(0x1C) | slippi_stage_bit(0x1F) | slippi_stage_bit(0x20))

/* Every round of `open` draws gives each stage of `want` once. */
static void rounds(uint32_t locked, uint32_t want, int open)
{
    unsigned used = 0;
    uint32_t seed = 12345;
    for (int round = 0; round < 200; round++) {
        uint32_t seen = 0;
        for (int i = 0; i < open; i++) {
            uint32_t bit;
            seed = seed * 1664525u + 1013904223u;
            bit = slippi_stage_bit(slippi_stage_pick(legal, LEGAL, locked, &used, seed >> 8));
            assert(bit && !(seen & bit));
            seen |= bit;
        }
        assert(seen == want);
    }
}

int main(void)
{
    uint32_t all = 0;
    unsigned used = 0;
    static const uint8_t odd[] = {0, 33, 200};
    for (int i = 0; i < LEGAL; i++) all |= slippi_stage_bit(legal[i]);
    rounds(0, all, LEGAL);                                  /* everything unlocked */
    rounds(NEW_SAVE, all & ~NEW_SAVE, 3);                   /* Fountain, Stadium, Yoshi's Story */
    rounds(~slippi_stage_bit(0x20), slippi_stage_bit(0x20), 1);
    rounds(0xFFFFFFFFu, all, LEGAL);                        /* nothing unlocked: any legal one */
    /* Every stage that is left can be drawn. */
    for (uint32_t r = 0, seen = 0; r < 3; r++) {
        used = 0;
        seen |= slippi_stage_bit(slippi_stage_pick(legal, LEGAL, NEW_SAVE, &used, r));
        assert(r < 2 || seen == (all & ~NEW_SAVE));
    }
    /* Ids without a bit are never locked, and an empty pool is Battlefield. */
    used = 0;
    assert(slippi_stage_pick(odd, 3, 0xFFFFFFFFu, &used, 1) == 33);
    used = 0;
    assert(slippi_stage_pick(legal, 0, 0, &used, 7) == 0x1F);
    puts("Slippi random stage tests passed");
    return 0;
}
