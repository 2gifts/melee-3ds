#ifndef MP_SOUND_TEST_RULES_H
#define MP_SOUND_TEST_RULES_H
/* Sound Test with the lid shut: the rules, shared by the menu (big endian),
 * the console services (sound_test.c) and the host test. Integers only. */
enum {
    MP_SOUND_TEST_SONGS = 80,
    MP_SOUND_TEST_NONE = 80 /* the menu's "no song started" value */
};

/* A started song keeps the console awake until the player stops it, even once
 * it has ended by itself: with the lid shut, only L and R could start another.
 * Without headphones the console sleeps as usual. */
static inline unsigned mp_sound_test_sleep_allowed(unsigned in_menu, unsigned started, unsigned headphones)
{
    return !in_menu || !started || !headphones;
}

/* The song L (forward 0) or R (forward 1) starts: next to the one started
 * last, or to the highlighted one when none is. Wraps at both ends. */
static inline unsigned mp_sound_test_step(unsigned started, unsigned highlighted, unsigned forward)
{
    unsigned song = started < MP_SOUND_TEST_SONGS ? started : highlighted;
    if (song >= MP_SOUND_TEST_SONGS)
        return 0;
    return (song + (forward ? 1 : MP_SOUND_TEST_SONGS - 1)) % MP_SOUND_TEST_SONGS;
}
#endif
