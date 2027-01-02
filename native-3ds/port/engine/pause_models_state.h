#ifndef MP_PAUSE_MODELS_STATE_H
#define MP_PAUSE_MODELS_STATE_H
/* Which fighters show their full model in a pause, and when.
 *
 * A pause begins on the low-poly models the match is played with. A full
 * model is prepared with draws that show nothing, a few parts a frame, then
 * faded in over the low-poly one, which then fades out over the full one (or
 * they are swapped at once). One is always solid.
 * One player is prepared at a time, as that is what takes the time: first the
 * one the pause camera looks at, then the others on screen. The next one does
 * not wait for a fade.
 * In later pauses a model is most likely still cached. Those are only checked,
 * with one draw that shows nothing. A check also prepares what it
 * finds missing, up to a time limit. If it reached that it is repeated, and
 * after MP_PAUSE_TRIES the model is prepared like a new one.
 * The check is also where a model is taken down to be recorded (MPPauseStill
 * below), so a model that was just prepared has one too. Each fades as soon as
 * its own check has passed and its record is there.
 * No engine types here: tests/pause_models_tests.c runs it on the host. */
/* One for each player, then one for the second fighter of each (Ice Climbers). */
#define MP_PAUSE_PLAYERS 6u
#define MP_PAUSE_SLOTS (2 * MP_PAUSE_PLAYERS)
#define MP_PAUSE_ALL ((1u << MP_PAUSE_SLOTS) - 1)
#define MP_PAUSE_PARTS_DONE 0xffffu
#define MP_PAUSE_TRIES 10u

/* IN: low poly is solid, the full model fades in. OUT: the full model is
 * solid, low poly fades out. */
enum { MP_PAUSE_LOW, MP_PAUSE_CHECK, MP_PAUSE_PREPARE, MP_PAUSE_IN, MP_PAUSE_OUT, MP_PAUSE_FULL };

typedef struct MPPauseModels {
    unsigned full;      /* slots that show the full model alone */
    unsigned prepared;  /* slots prepared in this pause, and checked */
    unsigned fresh;     /* slots prepared part by part, with their check to come */
    unsigned recorded;  /* set before a step: slots with a record, or that cannot have one */
    unsigned room;      /* set before a step: how many a frame may check */
    unsigned seen;      /* slots drawn since the last tick */
    unsigned away;      /* of those, slots out of the camera's view: after the others */
    unsigned unknown;   /* of those, slots with a model not prepared before */
    unsigned checking;  /* slots to check in this frame */
    unsigned drawn;     /* of those, slots whose check was really drawn */
    unsigned checked;   /* slots whose checks have been drawn */
    unsigned evicted;   /* slots that did not pass, in this pause */
    unsigned tries[MP_PAUSE_SLOTS]; /* checks that did not pass, in this pause */
    unsigned preparing; /* the slot being prepared, plus one; 0: none */
    unsigned part;      /* its first part to prepare in this frame */
    unsigned next;      /* and in the next one, as the draws report it */
    unsigned fade;      /* length of each half of a fade */
    unsigned frame[MP_PAUSE_SLOTS]; /* of its fade, from 1 to 2 * fade; 0: none */
} MPPauseModels;

static inline unsigned mp_pause_models_phase(const MPPauseModels* s, unsigned slot)
{
    if (slot >= MP_PAUSE_SLOTS || s->full >> slot & 1) return MP_PAUSE_FULL;
    if (s->frame[slot]) return s->frame[slot] > s->fade ? MP_PAUSE_OUT : MP_PAUSE_IN;
    if (s->checking >> slot & 1) return MP_PAUSE_CHECK;
    return s->preparing == slot + 1 && !s->checking ? MP_PAUSE_PREPARE : MP_PAUSE_LOW;
}

/* Who of WAITING is next: the one the camera looks at, then those in view. The
 * second fighter of a player (Nana) comes right after the first. */
static inline unsigned mp_pause_models_first(unsigned waiting, unsigned focus, unsigned away)
{
    if (focus < MP_PAUSE_SLOTS && waiting >> focus & 1) return focus;
    if (waiting & ~away) waiting &= ~away;
    unsigned player = focus < MP_PAUSE_SLOTS ? focus % MP_PAUSE_PLAYERS : 0;
    unsigned pair = 1u << player | 1u << (player + MP_PAUSE_PLAYERS);
    if (focus >= MP_PAUSE_SLOTS || !(waiting & pair))
        for (player = 0; !(waiting & (1u << player | 1u << (player + MP_PAUSE_PLAYERS))); ++player) {}
    return waiting >> player & 1 ? player : player + MP_PAUSE_PLAYERS;
}

/* Of the slot's model that fades: 1-254, the same where the two swap roles. */
static inline unsigned mp_pause_models_opacity(const MPPauseModels* s, unsigned slot)
{
    unsigned step = s->frame[slot];
    if (step > s->fade) step = 2 * s->fade + 1 - step;
    return step * 255 / (s->fade + 1);
}

/* The fighter being prepared did its parts up to END. */
static inline void mp_pause_models_parts(MPPauseModels* s, unsigned end)
{
    if (end < s->next) s->next = end;
}

static inline void mp_pause_models_end_fades(MPPauseModels* s, unsigned full)
{
    s->full = full;
    s->fresh = s->preparing = s->drawn = s->checking = s->checked = s->evicted = 0;
    for (unsigned i = 0; i < MP_PAUSE_SLOTS; ++i) s->frame[i] = s->tries[i] = 0;
}

/* Once per engine frame, after it was drawn, so the first frame of a pause is
 * all low poly. focus: the slot the camera looks at, or any other value for
 * none. force: full models at once (a picture). fade: the length of each
 * half, 0 to swap. passed, failed: slots whose check is through the renderer, and
 * was complete or ran out of time. */
static inline void mp_pause_models_step(MPPauseModels* s, unsigned paused, unsigned focus, unsigned force, unsigned fade, unsigned passed, unsigned failed)
{
    unsigned seen = s->seen & MP_PAUSE_ALL, unknown = s->unknown, away = s->away;
    s->seen = s->unknown = s->away = 0;
    if (!paused) {
        s->prepared = 0;
        mp_pause_models_end_fades(s, 0);
        return;
    }
    if (force) {
        s->prepared |= seen;
        mp_pause_models_end_fades(s, MP_PAUSE_ALL);
        return;
    }
    /* One that was out of view when its check was due has to have another. */
    unsigned drew_checks = s->checking;
    s->checked |= s->checking & s->drawn;
    s->checking = s->drawn = 0;
    s->prepared |= s->checked & passed;
    for (unsigned i = 0; i < MP_PAUSE_SLOTS; ++i)
        if ((s->checked & failed) >> i & 1 && ++s->tries[i] >= MP_PAUSE_TRIES) {
            if (s->fresh >> i & 1) s->prepared |= 1u << i; /* it does not get any better */
            else s->evicted |= 1u << i;
        }
    s->fresh &= ~s->prepared;
    s->checked &= ~(passed | failed);
    if (!seen) return; /* nothing was drawn */
    s->fade = fade;
    for (unsigned i = 0; i < MP_PAUSE_SLOTS; ++i)
        if (s->frame[i] && ++s->frame[i] > 2 * fade) {
            s->frame[i] = 0;
            s->full |= 1u << i;
        }
    if (s->preparing && !drew_checks && s->next == MP_PAUSE_PARTS_DONE && seen >> (s->preparing - 1) & 1) {
        s->fresh |= 1u << (s->preparing - 1);
        s->tries[s->preparing - 1] = 0;
        s->preparing = 0;
    }
    unsigned quick = seen & ~(s->full | s->prepared | s->checked) & (s->fresh | ~(s->evicted | unknown));
    for (unsigned n = 0; n < s->room && quick; ++n) {
        unsigned slot = mp_pause_models_first(quick, focus, away);
        s->checking |= 1u << slot;
        quick &= ~(1u << slot);
    }
    unsigned waiting = seen & ~(s->full | s->prepared | s->fresh) & (unknown | s->evicted);
    if (s->preparing) {
        unsigned slot = s->preparing - 1;
        if (!(waiting >> slot & 1) || (focus < MP_PAUSE_SLOTS && focus != slot && waiting >> focus & 1)) {
            s->preparing = 0;
        } else if (drew_checks) {
            /* that frame had no time for its parts */
        } else {
            s->part = s->next;
        }
    }
    for (unsigned i = 0; i < MP_PAUSE_SLOTS; ++i)
        if ((seen & s->prepared & s->recorded & ~s->full) >> i & 1 && !s->frame[i]) {
            if (fade) s->frame[i] = 1;
            else s->full |= 1u << i;
        }
    if (!s->preparing && waiting) {
        s->preparing = 1 + mp_pause_models_first(waiting, focus, away);
        s->part = 0;
    }
    s->next = MP_PAUSE_PARTS_DONE;
}

/* The fighters stand still, so a full model is recorded before it fades in and
 * from then on drawn from that record, which costs far less (still_mesh.h).
 * Its draws are taken down as part of its check. A model that became the full
 * one without a check (after a picture) is taken down while it is drawn. */
typedef struct MPPauseStill {
    unsigned waiting;   /* slots taken down, without an answer from the renderer yet */
    unsigned ready;     /* slots to draw from their record */
    unsigned refused;   /* slots whose model cannot be recorded */
    unsigned solid;     /* the slot to take down as it is drawn in this frame, plus one; 0: none */
    unsigned begun;     /* slots being taken down in this frame */
    unsigned finished;  /* slots that were in the last one */
    unsigned again;     /* slots to take down once more: their checks start over */
    unsigned passes[MP_PAUSE_SLOTS]; /* render passes taken down: some fighters are not drawn in all */
    unsigned serial[MP_PAUSE_SLOTS], last; /* which recording is meant */
} MPPauseStill;

/* Slot's model is drawn in PASS to be taken down. */
static inline void mp_pause_still_take(MPPauseStill* s, unsigned slot, unsigned pass)
{
    if (!(s->begun >> slot & 1)) {
        s->begun |= 1u << slot;
        s->passes[slot] = 0;
        s->serial[slot] = s->last = s->last % 0xffffffu + 1;
    }
    s->passes[slot] |= 1u << pass;
}

/* Once per engine frame, before mp_pause_models_step. failed: slots whose
 * check, and so their recording, was not complete. prepared, full: as they are
 * in MPPauseModels. seen: slots drawn in the last frame. may: a full model may be
 * taken down. answer: for each slot, the serial of its last recording x 4 + 1
 * ready, 2 refused, 3 to be taken down again. Returns 1 when all records are to be dropped. */
static inline unsigned mp_pause_still_step(MPPauseStill* s, unsigned paused, unsigned failed, unsigned prepared, unsigned full, unsigned seen, unsigned may, const unsigned* answer)
{
    s->solid = s->finished = s->again = 0;
    if (!paused) {
        unsigned any = s->begun | s->waiting | s->ready | s->refused;
        s->begun = s->waiting = s->ready = s->refused = 0;
        return any != 0;
    }
    s->waiting &= ~failed;
    s->ready &= ~failed;
    s->refused &= ~failed;
    for (unsigned i = 0; i < MP_PAUSE_SLOTS; ++i) {
        if (!(s->waiting >> i & 1) || answer[i] >> 2 != s->serial[i]) continue;
        s->waiting &= ~(1u << i);
        if ((answer[i] & 3) == 1) s->ready |= 1u << i;
        if ((answer[i] & 3) == 2) s->refused |= 1u << i;
        if ((answer[i] & 3) == 3) s->again |= 1u << i;
    }
    s->finished = s->begun;
    s->begun = 0;
    s->ready &= ~s->finished;
    s->refused &= ~s->finished;
    s->waiting |= s->finished & ~failed; /* what a failed check took down has parts missing */
    /* Nothing of it was drawn, or its check never passed. */
    s->refused |= prepared & ~full & ~(s->waiting | s->ready | s->again);
    unsigned next = may && !s->waiting ? full & seen & MP_PAUSE_ALL & ~(s->ready | s->refused) : 0;
    for (unsigned i = 0; next && !s->solid; ++i)
        if (next >> i & 1) s->solid = i + 1;
    return 0;
}

/* How many of its checks a frame may have: each takes a model down, and there
 * is room for JOBS that are not recorded yet. */
static inline unsigned mp_pause_still_room(const MPPauseStill* s, unsigned checked, unsigned jobs)
{
    unsigned busy = s->waiting | checked, n = 0;
    for (; busy; busy &= busy - 1) ++n;
    return n < jobs;
}
#endif
