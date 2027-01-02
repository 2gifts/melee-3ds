/* What a Slippi Direct match adds to the save (slippi_unlocks.h). Tested by tools/test_slippi_unlocks.py. */
#include <slippi_unlocks.h>

enum { NOT_ENDED = 0, NO_CONTEST = 7, RETRY = 8 };   /* MatchOutcome */

static void add(unsigned* counter, unsigned n, unsigned max)
{
    *counter = *counter >= max || n > max - *counter ? max : *counter + n;
}

int slippi_unlock_finished(int outcome)
{
    return outcome != NOT_ENDED && outcome != NO_CONTEST && outcome != RETRY;
}

int slippi_unlock_count(SlippiUnlockCounters* c, const SlippiUnlockMatch* m)
{
    add(&c->mewtwo_seconds, m->seconds, 0xFFFFFFFFu);
    add(&c->trophy_kos, m->kos, 0xFFFFFFFFu);
    add(&c->score_display_kos, m->kos, 0xFFFFFFFFu);
    if (!slippi_unlock_finished(m->outcome)) {
        return 0;
    }
    add(&c->fighter_matches, 1, 0xFFFFFFFFu);
    add(&c->stage_matches, 1, 0xFFFFFFFFu);
    add(&c->trophy_matches, 1, 0xFFFFFFFFu);
    add(&c->distance, m->distance, 0xFFFFFFFFu);
    add(&c->fighter_uses, 1, 0xFFFFu);
    return 1;
}
