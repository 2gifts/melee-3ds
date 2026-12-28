/* What is drawn of Pokemon Stadium's terrains while they change, and when
 * their pictures are taken. */
#include <assert.h>
#include <stdio.h>
#include "../port/engine/stadium_change.c"

static void set(int s, int old_model, int new_model, int count)
{
    state = s; from = old_model; to = new_model; lying = count;
}
/* Draw N frames; how many halves were taken, and the last frame of one. */
static int frames(int n, int* last)
{
    int taken = 0;
    for (int i = 1; i <= n; ++i) {
        int picture = picture_due();
        if (picture >= 0) {
            assert(pictures[picture].halves < 2); pictures[picture].halves++;
            taken++; if (last) *last = i;
        }
    }
    return taken;
}
static void change(int old_model, int new_model)
{
    static const int models[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9 };
    set(STANDING, 99, old_model, 500); assert(!mp_stadium_changing());
    for (unsigned i = 0; i < 9; ++i) assert(part_for(models[i]) == DRAW_MODEL);
    /* Loading, and sinking until it is flat. */
    for (int s = LOADING; s <= SINKING; ++s) {
        set(s, old_model, new_model, s == SINKING ? 0 : 200);
        assert(mp_stadium_changing() == (s == SINKING)); assert(!mp_stadium_fire_flat());
        for (unsigned i = 0; i < 9; ++i) assert(part_for(models[i]) == DRAW_MODEL);
    }
    for (int s = SINKING; s <= RISING; ++s) {
        set(s, old_model, new_model, 1);
        assert(mp_stadium_changing()); assert(mp_stadium_fire_flat() == (old_model == FIRE));
        for (unsigned i = 0; i < 9; ++i) {
            int m = models[i]; StadiumPart want = DRAW_MODEL;
            if (m == old_model) want = DRAW_PICTURE;
            else if (m == FLOOR && new_model == FLOOR && s == RISING) want = DRAW_PICTURE;
            else if (old_model == WATER && (m == 7 || m == 8)) want = DRAW_NOTHING;
            assert(part_for(m) == want);
        }
        assert(picture_due() == -1);
    }
    /* The step in which the old one goes. */
    set(6, old_model, new_model, 121); assert(!mp_stadium_changing());
    for (unsigned i = 0; i < 9; ++i) assert(part_for(models[i]) == DRAW_MODEL);
    assert(picture_due() == -1);
}
int main(void)
{
    static const int terrains[] = { 3, 4, 6, 9 };
    int last = 0;
    mp_stadium_change_begin();
    /* Without pictures, everything stays a model. */
    set(RISING, FLOOR, FIRE, 1); assert(part_for(FLOOR) == DRAW_MODEL);
    set(RISING, WATER, FLOOR, 1); assert(part_for(WATER) == DRAW_MODEL && part_for(FLOOR) == DRAW_MODEL && part_for(7) == DRAW_MODEL);
    mp_stadium_change_begin();
    pictures[FLOOR_PICTURE].halves = 1; set(RISING, FLOOR, FIRE, 1); assert(part_for(FLOOR) == DRAW_MODEL);

    /* The floor's: once in a match, in two frames. */
    mp_stadium_change_begin(); assert(frames(FLOOR_WAIT - 1, NULL) == 0);
    assert(frames(1000, &last) == 2); assert(last == 1 + FLOOR_WAIT);
    for (int round = 0; round < 3; ++round)
        for (int i = 0; i < 4; ++i) {
            int t = terrains[i];
            change(FLOOR, t);
            assert(pictures[TERRAIN_PICTURE].halves == 0);
            set(STANDING, FLOOR, t, 500);
            assert(frames(1000, &last) == 2 && last == 2 * TERRAIN_WAIT);
            change(t, FLOOR);
            assert(pictures[TERRAIN_PICTURE].halves == 2);
            set(STANDING, t, FLOOR, 500); assert(frames(1000, NULL) == 0);
            assert(pictures[TERRAIN_PICTURE].halves == 0 && pictures[FLOOR_PICTURE].halves == 2);
        }
    /* A terrain that leaves before both halves are there stays a model; the
     * second half may still come while it loads and sinks. */
    set(STANDING, FLOOR, 6, 500); assert(frames(TERRAIN_WAIT, NULL) == 1);
    set(SINKING, 6, FLOOR, 3); assert(part_for(6) == DRAW_MODEL && picture_due() == -1);
    set(SINKING, 6, FLOOR, 0); assert(frames(TERRAIN_WAIT, NULL) == 1);
    set(SINKING, 6, FLOOR, 1); assert(part_for(6) == DRAW_PICTURE);
    /* A new match takes its own. */
    mp_stadium_change_begin(); assert(frames(1000, NULL) == 2);
    puts("Stadium change: ok");
    return 0;
}
