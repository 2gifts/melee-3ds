/* The order and timing of full models in a pause (port/engine/pause_models_state.h). */
#include <assert.h>
#include <stdio.h>
#include "../port/engine/pause_models_state.h"

enum { FADE = 4, NONE = 10 };
#define PHASE(slot) mp_pause_models_phase(&s, slot)
/* One drawn frame: SEEN slots are on screen, the current one prepares 3 of its 9 parts,
 * and a check passes at once. */
static void frame(MPPauseModels* s, unsigned seen, unsigned focus, unsigned fade)
{
    s->seen |= seen; s->unknown |= seen;
    if (s->preparing && seen >> (s->preparing - 1) & 1)
        mp_pause_models_parts(s, s->part + 3 >= 9 ? MP_PAUSE_PARTS_DONE : s->part + 3);
    s->recorded = MP_PAUSE_ALL; s->room = 1; s->drawn = s->checking;
    mp_pause_models_step(s, 1, focus, 0, fade, s->checking, 0);
}
int main(void)
{
    MPPauseModels s = {0};
    /* Playing: always low poly. */
    s.seen = 3; mp_pause_models_step(&s, 0, NONE, 0, FADE, 0, 0);
    assert(PHASE(0) == MP_PAUSE_LOW && PHASE(1) == MP_PAUSE_LOW);
    /* The focused player comes first, and only one is prepared at a time. */
    frame(&s, 3, 1, FADE); assert(PHASE(1) == MP_PAUSE_PREPARE && PHASE(0) == MP_PAUSE_LOW);
    frame(&s, 3, 1, FADE); assert(s.part == 3);
    frame(&s, 3, 1, FADE); assert(s.part == 6);
    /* Then its check; the next one starts with the first one's fade, which goes up, then down for low poly. */
    frame(&s, 3, 1, FADE); assert(PHASE(1) == MP_PAUSE_CHECK && PHASE(0) == MP_PAUSE_LOW);
    frame(&s, 3, 1, FADE); assert(PHASE(1) == MP_PAUSE_IN && PHASE(0) == MP_PAUSE_PREPARE && s.part == 0);
    unsigned last = 0;
    for (int i = 0; i < 2 * FADE; ++i) {
        unsigned now = mp_pause_models_opacity(&s, 1);
        assert(PHASE(1) == (i < FADE ? MP_PAUSE_IN : MP_PAUSE_OUT) && now > 0 && now < 255);
        assert(i < FADE ? now > last : i == FADE ? now == last : now < last);
        /* Both fade at once, each on its own clock. */
        assert(PHASE(0) == (i < 3 ? MP_PAUSE_PREPARE : i < 4 ? MP_PAUSE_CHECK : i < 4 + FADE ? MP_PAUSE_IN : MP_PAUSE_OUT));
        last = now; frame(&s, 3, 1, FADE);
    }
    assert(PHASE(1) == MP_PAUSE_FULL && PHASE(0) == MP_PAUSE_OUT && s.frame[0] == FADE + 1);
    /* A frame that was not drawn changes nothing. */
    MPPauseModels before = s; mp_pause_models_step(&s, 1, 1, 0, FADE, 0, 0);
    assert(s.frame[0] == before.frame[0] && s.full == before.full && s.preparing == before.preparing);
    for (int i = 0; i < FADE; ++i) frame(&s, 3, 1, FADE);
    assert(PHASE(0) == MP_PAUSE_FULL && !s.preparing);
    /* Unpausing ends it at once; the next pause prepares again. */
    mp_pause_models_step(&s, 0, 1, 0, FADE, 0, 0); assert(!s.full && PHASE(1) == MP_PAUSE_LOW);
    frame(&s, 3, 1, FADE); assert(PHASE(0) == MP_PAUSE_LOW && PHASE(1) == MP_PAUSE_PREPARE && s.part == 0);
    for (int i = 0; i < 4; ++i) frame(&s, 3, 1, 0);
    assert(PHASE(1) == MP_PAUSE_FULL && PHASE(0) == MP_PAUSE_PREPARE); /* no fade: swapped */
    /* A new focus takes over while another is being prepared. */
    s = (MPPauseModels) {0}; frame(&s, 7, 0, FADE); frame(&s, 7, 2, FADE);
    assert(PHASE(2) == MP_PAUSE_PREPARE && PHASE(0) == MP_PAUSE_LOW);
    /* Someone who leaves the screen waits until they are back. */
    s = (MPPauseModels) {0}; frame(&s, 3, 0, FADE); frame(&s, 2, 0, FADE);
    assert(PHASE(0) == MP_PAUSE_LOW && PHASE(1) == MP_PAUSE_PREPARE);
    /* Two fighters in a slot: the slower one decides. */
    s = (MPPauseModels) {0}; frame(&s, 1, 0, FADE);
    s.seen = s.unknown = 1; mp_pause_models_parts(&s, MP_PAUSE_PARTS_DONE); mp_pause_models_parts(&s, 5);
    mp_pause_models_step(&s, 1, 0, 0, FADE, 0, 0); assert(s.part == 5);
    /* A picture: everyone at once, also in the middle of a fade. */
    s = (MPPauseModels) {0}; for (int i = 0; i < 5; ++i) frame(&s, 3, 0, FADE);
    assert(PHASE(0) == MP_PAUSE_IN);
    s.seen = 3; mp_pause_models_step(&s, 1, 0, 1, FADE, 0, 0);
    for (unsigned i = 0; i < MP_PAUSE_SLOTS; ++i) assert(PHASE(i) == MP_PAUSE_FULL);
    /* A later pause: four players whose models are cached. Two checks a frame, the focused one first... */
    s = (MPPauseModels) {0};
    #define KNOWN(passed, failed) (s.seen = 15, s.drawn = s.checking, s.recorded = MP_PAUSE_ALL, s.room = 2, mp_pause_models_step(&s, 1, 3, 0, FADE, passed, failed))
    KNOWN(0, 0); assert(s.checking == 9 && PHASE(3) == MP_PAUSE_CHECK && PHASE(1) == MP_PAUSE_LOW);
    KNOWN(0, 0); assert(s.checking == 6 && !s.preparing);
    /* ...and each fades once its own has passed. One ran out of time, and is checked again at once. */
    KNOWN(8, 1); assert(PHASE(3) == MP_PAUSE_IN && PHASE(0) == MP_PAUSE_CHECK && PHASE(1) == MP_PAUSE_LOW && !s.preparing);
    KNOWN(6, 0); assert(PHASE(1) == MP_PAUSE_IN && PHASE(2) == MP_PAUSE_IN && PHASE(0) == MP_PAUSE_LOW);
    KNOWN(1, 0); assert(PHASE(0) == MP_PAUSE_IN && !s.checking && !s.checked);
    /* Those out of view come after the others. */
    s = (MPPauseModels) {0}; s.away = 3; KNOWN(0, 0); assert(s.checking == 12); s.away = 3; KNOWN(0, 0); assert(s.checking == 3);
    assert(mp_pause_models_first(6, 9, 2) == 2 && mp_pause_models_first(6, 9, 6) == 1 && mp_pause_models_first(7, 1, 2) == 1);
    /* Nana (6 + the player) right after Popo: the player's own pair first, then pair by pair; out of view later. */
    { static const unsigned order[] = {2, 8, 0, 6, 1, 3}; unsigned waiting = 0x14f;
      for (unsigned i = 0; i < 6; ++i) { unsigned slot = mp_pause_models_first(waiting, 2, 0); assert(slot == order[i]); waiting &= ~(1u << slot); } assert(!waiting); }
    assert(mp_pause_models_first(0x4a, 9, 0) == 3 && mp_pause_models_first(0x4a, 99, 0) == 6 && mp_pause_models_first(0x48, 99, 0) == 6);
    assert(mp_pause_models_first(0x102, 2, 0x100) == 1 && mp_pause_models_first(0x100, 2, 0x100) == 8);
    /* One that never passes is prepared in the end, and holds up nobody. */
    s = (MPPauseModels) {0}; for (int i = 0; i < 100 && !s.evicted; ++i) KNOWN(14, 1);
    assert(s.evicted == 1 && PHASE(0) == MP_PAUSE_PREPARE && PHASE(1) >= MP_PAUSE_IN);
    mp_pause_models_parts(&s, MP_PAUSE_PARTS_DONE); KNOWN(0, 0); assert(PHASE(0) == MP_PAUSE_CHECK);
    MPPauseModels again = s; KNOWN(1, 0); assert(PHASE(0) == MP_PAUSE_IN);
    /* Not even then does it pass: it is shown all the same. */
    s = again; for (unsigned i = 0; i < 3 * MP_PAUSE_TRIES && !(s.prepared & 1); ++i) KNOWN(0, 1);
    assert(s.prepared & 1 && PHASE(0) >= MP_PAUSE_IN);
    /* A fade waits for the record, others do not wait for it. No room: no check. */
    s = (MPPauseModels) {0}; KNOWN(0, 0);
    s.seen = 15; s.drawn = s.checking; s.recorded = 1; s.room = 0; mp_pause_models_step(&s, 1, 3, 0, FADE, 9, 0);
    assert(PHASE(0) == MP_PAUSE_IN && PHASE(3) == MP_PAUSE_LOW && s.prepared == 9 && !s.checking);
    KNOWN(0, 0); assert(PHASE(3) == MP_PAUSE_IN && s.checking == 6);
    /* Out of view when its check was due: it has not passed, and is checked when it is back. */
    s = (MPPauseModels) {0}; KNOWN(0, 0); s.seen = 6; s.drawn = 8; mp_pause_models_step(&s, 1, 3, 0, FADE, 9, 0);
    assert(PHASE(3) == MP_PAUSE_LOW && s.prepared == 8 && !(s.checked & 1)); KNOWN(0, 0); assert(PHASE(0) == MP_PAUSE_CHECK && PHASE(3) == MP_PAUSE_IN);
    /* A check that failed while nobody was in view has still failed. */
    s = (MPPauseModels) {0}; KNOWN(0, 0); KNOWN(0, 0); s.seen = 0; s.drawn = s.checking; mp_pause_models_step(&s, 1, 3, 0, FADE, 0, 8);
    assert(!s.prepared); KNOWN(0, 0); assert(PHASE(3) == MP_PAUSE_CHECK);
    /* A new fighter among them is prepared in the frames without checks. */
    #define NEWCOMER(passed) (s.unknown = 2, KNOWN(passed, 0))
    s = (MPPauseModels) {0}; NEWCOMER(0); assert(s.checking == 9 && PHASE(1) == MP_PAUSE_LOW);
    NEWCOMER(0); assert(s.checking == 4 && PHASE(1) == MP_PAUSE_LOW);
    NEWCOMER(9); assert(PHASE(0) == MP_PAUSE_IN && PHASE(3) == MP_PAUSE_IN && PHASE(1) == MP_PAUSE_PREPARE && s.part == 0);
    mp_pause_models_parts(&s, 5); NEWCOMER(4); assert(PHASE(2) == MP_PAUSE_IN && PHASE(1) == MP_PAUSE_PREPARE && s.part == 5);
    /* Recording the full models: taken down with their checks, drawn from the record once it is there. */
    MPPauseStill r = {0}; unsigned answer[MP_PAUSE_SLOTS] = {0};
#define STILL(paused, failed, prepared, full, may) mp_pause_still_step(&r, paused, failed, prepared, full, 15, may, answer)
    assert(!STILL(0, 0, 0, 0, 1));
    mp_pause_still_take(&r, 2, 0); mp_pause_still_take(&r, 2, 2); mp_pause_still_take(&r, 0, 1);
    assert(r.passes[2] == 5 && r.serial[2] == 1 && r.serial[0] == 2);
    assert(!STILL(1, 0, 0, 0, 1) && r.finished == 5 && r.waiting == 5);
    assert(mp_pause_still_room(&r, 0, 3) && mp_pause_still_room(&r, 4, 3) && !mp_pause_still_room(&r, 2, 3));
    /* One check was not complete: what was taken down is not used, whatever comes of it. */
    answer[0] = 2 * 4 + 1; STILL(1, 1, 4, 0, 1); assert(!r.finished && r.waiting == 4 && !r.ready && !r.refused);
    answer[2] = 1 * 4 + 1; mp_pause_still_take(&r, 0, 0); STILL(1, 0, 4, 0, 1); assert(r.ready == 4 && r.waiting == 1); /* an old answer */
    answer[0] = 3 * 4 + 2; STILL(1, 0, 5, 0, 1); assert(r.ready == 4 && r.refused == 1 && !r.waiting);
    /* Shown without ever having passed, or nothing of it was drawn: drawn as always. */
    STILL(1, 0, 7, 0, 1); assert(r.refused == 3 && r.ready == 4);
    /* Its check failed in the very frame it was taken down in: whatever the
     * renderer makes of that is not used, even if the model fades in anyway. */
    r = (MPPauseStill) {0}; mp_pause_still_take(&r, 0, 0); STILL(1, 1, 1, 0, 1); answer[0] = r.serial[0] * 4 + 1;
    assert(r.finished == 1 && !r.waiting && r.refused == 1); STILL(1, 0, 1, 0, 1); assert(!r.ready && r.refused == 1);
    /* The same in a picture: it is taken down again, as it is drawn. */
    r = (MPPauseStill) {0}; mp_pause_still_take(&r, 0, 0); STILL(1, 1, 0, 0, 0); STILL(1, 0, 1, 1, 1); assert(!r.ready && r.solid == 1);
    /* To be taken down again: not refused, its check starts over. */
    r = (MPPauseStill) {0}; mp_pause_still_take(&r, 0, 0); STILL(1, 0, 0, 0, 1); answer[0] = r.serial[0] * 4 + 3;
    STILL(1, 0, 1, 0, 1); assert(r.again == 1 && !r.refused && !r.waiting); STILL(1, 0, 0, 0, 1); assert(!r.again && !r.refused);
    /* Full models without a record, as after a picture: taken down one at a time, but not during one. */
    r = (MPPauseStill) {0}; STILL(1, 0, 15, MP_PAUSE_ALL, 0); assert(!r.solid && !r.refused);
    STILL(1, 0, 15, MP_PAUSE_ALL, 1); assert(r.solid == 1); mp_pause_still_take(&r, 0, 0);
    STILL(1, 0, 15, MP_PAUSE_ALL, 1); assert(!r.solid && r.waiting == 1);
    answer[0] = r.serial[0] * 4 + 3; STILL(1, 0, 15, MP_PAUSE_ALL, 1); assert(r.solid == 1 && !r.waiting); /* there was no room */
    assert(STILL(0, 0, 0, 0, 1) == 0); mp_pause_still_take(&r, 1, 0); assert(STILL(0, 0, 0, 0, 1) && !STILL(0, 0, 0, 0, 1));
#undef STILL
    puts("pause models: ok");
    return 0;
}
