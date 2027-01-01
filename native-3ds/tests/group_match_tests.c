/* Host tests for group play's match rules (port/engine/group/match_rules.c): the pause legends and pictures follow the
 * pause's owner, and the shooter's pads while its picture is saved. Run by tools/test_group.py. */
#include <group_rules.h>
#include <stdio.h>

static int failures;
#define CHECK(c) do { if (!(c)) { printf("group_match: FAIL line %d: %s\n", __LINE__, #c); ++failures; } } while (0)

/* Consoles in lockstep around the shooter: every pad arrives `delay` frames after it is sent, a Start edge from the
 * pauser unpauses. Start is down on the frames `presses` says; the picture is asked for at frame `shot` and, once taken,
 * takes `save` frames. Checks that a taken picture is never overtaken by an unpause. Returns the frame that unpaused. */
static int play(int delay, int shot, int save, int (*presses)(int), int* taken)
{
    GrShotPad gate = {0};
    unsigned wire[400] = {0};
    int saving = 0, marked = 0, f;
    *taken = 0;
    for (f = 1; f < 400 - delay; f++) {
        wire[f + delay] = gr_shot_pad(&gate, saving, f, presses(f) ? GR_PAD_START : 0);
        if ((wire[f] & GR_PAD_START) && !(wire[f - 1] & GR_PAD_START)) {
            CHECK(!marked);              /* never while a taken picture is saved */
            return f;
        }
        if (f == shot) {
            saving = 1;
        } else if (saving && !marked && gr_shot_held(&gate, delay)) {
            marked = f;
            *taken = 1;
        } else if (marked && f >= marked + save) {
            saving = marked = 0;
        }
    }
    return 0;
}
static int never(int f) { (void) f; return 0; }
static int just_before(int f) { return f == 49 || f == 50; }   /* on its way when the picture is asked for */
static int mashing(int f) { return f > 50 && f % 4 < 2; }
static int leaning(int f) { return f > 55 && f < 300; }        /* held from the save until long after it */
static int leaning_then_again(int f) { return leaning(f) || f == 310; }

static void shot_pad_tests(void)
{
    GrShotPad gate = {0};
    int delay, taken, f;
    for (delay = 1; delay <= 15; delay++) {
        CHECK(play(delay, 50, 60, never, &taken) == 0 && taken);
        /* the unpause was sent first: it wins, and no picture is taken */
        CHECK(play(delay, 50, 60, just_before, &taken) == 49 + delay && !taken);
        /* tapping Start all along unpauses only once the picture is saved */
        f = play(delay, 50, 60, mashing, &taken);
        CHECK(taken && f > 50 + 60 + delay && f <= 50 + 60 + 3 * delay + 8);
        /* a Start pressed while saving and never let go does not unpause late; the next press does */
        CHECK(play(delay, 50, 60, leaning, &taken) == 0 && taken);
        CHECK(play(delay, 50, 60, leaning_then_again, &taken) == 310 + delay && taken);
    }
    /* nothing else is touched, and quitting the match goes out */
    CHECK(gr_shot_pad(&gate, 1, 10, 0xEFFF) == 0xEFFF);
    CHECK(gr_shot_pad(&gate, 1, 11, 0xFFFF & ~GR_PAD_A) == (0xFFFF & ~GR_PAD_A & ~GR_PAD_START));
    CHECK(gr_shot_pad(&gate, 1, 12, GR_PAD_L | GR_PAD_R | GR_PAD_A | GR_PAD_START) ==
          (GR_PAD_L | GR_PAD_R | GR_PAD_A | GR_PAD_START));
    CHECK(gr_shot_pad(&gate, 0, 13, GR_PAD_START) == 0);        /* still down from before */
    CHECK(gr_shot_pad(&gate, 0, 14, 0) == 0);
    CHECK(gr_shot_pad(&gate, 0, 15, GR_PAD_START) == GR_PAD_START);
    CHECK(!gr_shot_held(&gate, 0));                             /* no picture, nothing held */
}

int main(void)
{
    int me, pauser;
    /* outside a group every pause shows its legends, whoever paused */
    for (pauser = 0; pauser < 4; pauser++) {
        CHECK(gr_pause_legend_shown(0, 0, pauser));
    }
    /* in a group only the console whose port paused sees them */
    for (me = 0; me < 4; me++) {
        for (pauser = 0; pauser < 4; pauser++) {
            CHECK(gr_pause_legend_shown(1, me, pauser) == (me == pauser));
        }
    }
    /* P1 paused, then dropped: its pause is released for it; P2 pausing next owns the new pause */
    CHECK(!gr_pause_legend_shown(1, 1, 0));
    CHECK(gr_pause_legend_shown(1, 1, 1));
    CHECK(!gr_pause_legend_shown(1, 2, 1));

    /* Mew, Celebi and the stages' other music: this save's say outside a group; in one, only the match's bits */
    CHECK(gr_unlocked(0, -1, GR_UNLOCK_FIGHTERS, 1) && !gr_unlocked(0, -1, GR_UNLOCK_FIGHTERS, 0));
    CHECK(gr_unlocked(1, GR_UNLOCK_FIGHTERS, GR_UNLOCK_FIGHTERS, 0) && !gr_unlocked(1, GR_UNLOCK_FIGHTERS, GR_UNLOCK_CELEBI, 1));
    CHECK(!gr_unlocked(1, 0, GR_UNLOCK_FIGHTERS, 1));
    CHECK(gr_unlocks_in_block(0) == 0 && gr_unlocks_in_block(1) == 0);          /* a sudden death alone unlocks nothing */
    CHECK(gr_unlocks_in_block(2) == GR_UNLOCK_FIGHTERS && gr_unlocks_in_block(4) == GR_UNLOCK_CELEBI);
    CHECK(gr_unlocks_in_block(7) == (GR_UNLOCK_FIGHTERS | GR_UNLOCK_CELEBI) && gr_unlocks_in_block(0x80) == 0);
    CHECK(gr_unlocks_in_block(GR_UNLOCK_ALL << 1) == GR_UNLOCK_ALL);
    CHECK(gr_unlocks_in_block(1 | GR_UNLOCK_STAGES << 1) == GR_UNLOCK_STAGES);
    /* auto handicap: saved only when the match was played with this player's own tag and handicap */
    CHECK(gr_match_hc_mine(3, 3, 8, 8) && gr_match_hc_mine(0x78, 0x78, 5, 5));
    CHECK(!gr_match_hc_mine(3, 3, 2, 8) && !gr_match_hc_mine(0x78, 0x78, 2, 5));   /* the CPU's */
    CHECK(!gr_match_hc_mine(3, 0x78, 5, 5) && !gr_match_hc_mine(0x78, 3, 5, 5) && !gr_match_hc_mine(4, 3, 5, 5));
    CHECK(gr_match_hc_mine(3, 3, 0, 0));                                           /* a save without one yet */
    /* pause pictures: on one console the pauser is always the player here; a Slippi match has none; in a group only the
     * pausing port's console takes them */
    for (pauser = 0; pauser < 4; pauser++) {
        CHECK(gr_pause_shot_allowed(0, 0, 0, pauser));
    }
    CHECK(!gr_pause_shot_allowed(1, 0, 0, 0));
    CHECK(!gr_pause_shot_allowed(1, 0, 1, 1));
    for (me = 0; me < 4; me++) {
        for (pauser = 0; pauser < 4; pauser++) {
            CHECK(gr_pause_shot_allowed(1, 1, me, pauser) == (me == pauser));
        }
    }
    shot_pad_tests();
    if (failures == 0) {
        printf("group_match: ok\n");
    }
    return failures != 0;
}
