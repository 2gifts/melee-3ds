/* What a Slippi Direct match adds to this console's save (port/engine/slippi/unlock_rules.c, pure; the save's side is
 * online_mode.c). Direct is not a VS. Mode match, so the VS. totals, play time and Records stay as they are. It adds to
 * the separate counters that hidden fighters, stages and trophies are unlocked by, which only VS. Mode moves in vanilla,
 * and only for this console's player: the opponent is not here, and counts as a CPU would. */
#ifndef MP_SLIPPI_UNLOCKS_H
#define MP_SLIPPI_UNLOCKS_H

/* This console's player in the match that ended. */
typedef struct {
    int outcome;             /* MatchOutcome */
    unsigned seconds;
    unsigned kos;            /* of others, not self-destructs */
    unsigned distance;
} SlippiUnlockMatch;

/* The save's counters. */
typedef struct {
    unsigned fighter_matches, stage_matches, trophy_matches;   /* matches played, one count for each kind of unlock */
    unsigned mewtwo_seconds;
    unsigned trophy_kos, score_display_kos;
    unsigned distance;
    unsigned fighter_uses;   /* matches with the fighter played (16 bits in the save) */
} SlippiUnlockCounters;

/* Was the match played to its end? One that was quit, disconnected or desynced (No Contest), or never ended, is not. */
int slippi_unlock_finished(int outcome);
/* Adds the match, each counter stopping at its maximum as vanilla's do. An unfinished match adds only its time and KOs,
 * as in VS. Mode. Returns slippi_unlock_finished: whether the fighter and the bonuses count too. */
int slippi_unlock_count(SlippiUnlockCounters* c, const SlippiUnlockMatch* m);

#endif
