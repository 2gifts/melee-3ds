#include <3ds.h>
#include <stdio.h>
#include "../engine/sound_test_rules.h"
#include "lid.h"
/* Melee's Sound Test as a music player: with headphones in and a song
 * started, shutting the lid does not put the console to sleep.
 *
 * Sleep is refused before the lid shuts (lid.c), and the lid is polled for
 * L and R.
 *
 * Everything runs on the engine thread. */
extern void mp_native_log(const char*);
extern int mp_native_headphones(void);

/* Polls without a menu step before the menu counts as left. A frame can pass
 * without a step; allowing sleep then would suspend a console with its lid
 * shut in the middle of a song. */
#define LEFT_POLLS 60

static unsigned stepped, started, active, missed;
static unsigned lid_shut, headphones;
static unsigned sleep_allowed = 1;

static void apply(unsigned allow)
{
    if (sleep_allowed == allow)
        return;
    sleep_allowed = allow;
    mp_native_keep_awake(MP_AWAKE_SOUND_TEST, !allow);
    char text[96];
    snprintf(text, sizeof(text), "Sound Test: song=%u headphones=%u lid=%s; sleep %s\n", started, headphones,
             lid_shut ? "shut" : "open", allow ? "allowed" : "refused");
    mp_native_log(text);
}

/* The menu, every step. Returns whether the lid is shut. */
unsigned mp_native_sound_test(unsigned song_started)
{
    stepped = 1;
    started = song_started;
    return lid_shut;
}

/* Every engine frame, before aptMainLoop. */
void mp_native_sound_test_poll(void)
{
    if (stepped) {
        stepped = missed = 0;
        active = 1;
    } else if (!active) {
        return;
    } else if (++missed >= LEFT_POLLS) {
        active = started = lid_shut = headphones = 0;
        apply(1);
        return;
    }
    int lid = mp_native_lid();
    lid_shut = lid > 0;
    headphones = mp_native_headphones() != 0;
    /* Without a lid reading L and R cannot work: sleep as usual. */
    apply(lid < 0 || mp_sound_test_sleep_allowed(1, started, headphones));
}

void mp_native_sound_test_exit(void)
{
    active = stepped = started = lid_shut = headphones = missed = 0;
    apply(1);
}
