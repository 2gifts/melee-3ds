#include <3ds.h>
#include <stdio.h>
#ifdef MP_SMOKE_TEST
#include <unistd.h>
#endif
#include "../engine/sound_test_rules.h"
/* Melee's Sound Test as a music player: with headphones in and a song
 * started, shutting the lid does not put the console to sleep.
 *
 * The system asks about sleep at the moment the lid shuts and libctru answers
 * from its flag, so sleep is refused beforehand, not in response. No APT hook
 * reports a lid that shuts while sleep is refused, so the lid is polled (for
 * L and R).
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
static int ptmu; /* 0 not opened, 1 open, -1 unavailable */

#ifdef MP_SMOKE_TEST
/* Azahar's lid is always open. Validation builds can shut it from the
 * debugger (0 or 1; -1 reads the lid) or with a file on the SD card. */
volatile int mp_test_lid_shut = -1;
static int test_lid(void)
{
    static unsigned polls, file;
    if (mp_test_lid_shut >= 0)
        return mp_test_lid_shut;
    if (polls++ % 30 == 0)
        file = access("sdmc:/3ds/melee/test-lid-shut", F_OK) == 0;
    return file ? 1 : -1;
}
#endif

/* 1 shut, 0 open, -1 unknown. */
static int read_lid(void)
{
#ifdef MP_SMOKE_TEST
    int test = test_lid();
    if (test >= 0)
        return test;
#endif
    if (!ptmu) {
        ptmu = R_SUCCEEDED(ptmuInit()) ? 1 : -1;
        if (ptmu < 0)
            mp_native_log("Sound Test: lid state unavailable\n");
    }
    u8 open = 1;
    if (ptmu < 0 || R_FAILED(PTMU_GetShellState(&open)))
        return -1;
    return !open;
}

static void apply(unsigned allow)
{
    if (sleep_allowed == allow)
        return;
    sleep_allowed = allow;
    aptSetSleepAllowed(allow != 0);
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
    int lid = read_lid();
    lid_shut = lid > 0;
    headphones = mp_native_headphones() != 0;
    /* Without a lid reading L and R cannot work: sleep as usual. */
    apply(lid < 0 || mp_sound_test_sleep_allowed(1, started, headphones));
}

void mp_native_sound_test_exit(void)
{
    active = stepped = started = lid_shut = headphones = missed = 0;
    apply(1);
    if (ptmu > 0)
        ptmuExit();
    ptmu = 0;
}
