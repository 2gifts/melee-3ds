/* Host tests for what a Direct match adds to the save (port/engine/slippi/unlock_rules.c). Run by
 * tools/test_slippi_unlocks.py. */
#include <slippi_unlocks.h>
#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(c) do { if (!(c)) { printf("slippi_unlocks: FAIL line %d: %s\n", __LINE__, #c); ++failures; } } while (0)

static SlippiUnlockCounters after(SlippiUnlockCounters c, int outcome, unsigned seconds, unsigned kos, unsigned distance)
{
    SlippiUnlockMatch m = { outcome, seconds, kos, distance };
    CHECK(slippi_unlock_count(&c, &m) == slippi_unlock_finished(outcome));
    return c;
}

static int same(SlippiUnlockCounters a, SlippiUnlockCounters b)
{
    return memcmp(&a, &b, sizeof a) == 0;
}

int main(void)
{
    const SlippiUnlockCounters save = { 10, 20, 30, 400, 50, 60, 700, 8 };
    const SlippiUnlockCounters full = { ~0u, ~0u, ~0u, ~0u, ~0u, ~0u, ~0u, 0xFFFF };
    SlippiUnlockCounters c;
    int outcome, i;

    /* time out, last stock: one match each, this player's time, KOs and distance */
    for (outcome = 1; outcome <= 2; outcome++) {
        CHECK(same(after(save, outcome, 120, 4, 1000), (SlippiUnlockCounters){ 11, 21, 31, 520, 54, 64, 1700, 9 }));
    }
    /* quit, disconnected or desynced; a retry; no result at all: only time and KOs */
    CHECK(same(after(save, 7, 120, 3, 1000), (SlippiUnlockCounters){ 10, 20, 30, 520, 53, 63, 700, 8 }));
    CHECK(same(after(save, 8, 120, 3, 1000), (SlippiUnlockCounters){ 10, 20, 30, 520, 53, 63, 700, 8 }));
    CHECK(same(after(save, 0, 0, 0, 0), save));

    /* every counter stops at its maximum instead of starting over */
    CHECK(same(after(full, 2, 120, 4, 1000), full));
    c = save;
    c.mewtwo_seconds = c.trophy_kos = c.distance = ~0u - 3;
    c = after(c, 2, 120, 4, 1000);
    CHECK(c.mewtwo_seconds == ~0u && c.trophy_kos == ~0u && c.distance == ~0u);

    /* a new save: 50 finished matches are 50, whatever was quit in between */
    memset(&c, 0, sizeof c);
    for (i = 0; i < 50; i++) {
        c = after(c, 2, 180, 4, 0);
        c = after(c, 7, 10, 0, 0);
    }
    CHECK(c.fighter_matches == 50 && c.stage_matches == 50 && c.trophy_matches == 50 && c.fighter_uses == 50);
    CHECK(c.mewtwo_seconds == 50 * 190);
    if (failures == 0) {
        printf("slippi_unlocks: ok\n");
    }
    return failures != 0;
}
