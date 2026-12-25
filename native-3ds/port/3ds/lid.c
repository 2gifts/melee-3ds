#include <3ds.h>
#ifdef MP_SMOKE_TEST
#include <unistd.h>
#endif
#include <stdio.h>
#include "lid.h"
/* The system asks about sleep at the moment the lid shuts and libctru answers
 * from its flag, so sleep is refused beforehand, not in response. No APT hook
 * reports a lid that shuts while sleep is refused, so whoever refuses it polls
 * the lid. Allowing sleep again with the lid shut suspends the console at once.
 *
 * Refusing sleep does not keep the internet: when the lid shuts, the system
 * takes the Wi-Fi for StreetPass unless a program holds it (ndm:u).
 *
 * Everything runs on the engine thread. */
extern void mp_native_log(const char*);

static unsigned awake; /* MP_AWAKE_* bits */
static int ptmu;       /* 0 not opened, 1 open, -1 unavailable */
static int wifi_held;
static unsigned home_refused;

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

int mp_native_lid(void)
{
#ifdef MP_SMOKE_TEST
    int test = test_lid();
    if (test >= 0)
        return test;
#endif
    if (!ptmu) {
        ptmu = R_SUCCEEDED(ptmuInit()) ? 1 : -1;
        if (ptmu < 0)
            mp_native_log("Lid state unavailable\n");
    }
    u8 open = 1;
    if (ptmu < 0 || R_FAILED(PTMU_GetShellState(&open)))
        return -1;
    return !open;
}

static void hold_wifi(void)
{
    char text[80];
    Result rc = ndmuInit();
    if (R_SUCCEEDED(rc)) {
        rc = NDMU_EnterExclusiveState(NDM_EXCLUSIVE_STATE_INFRASTRUCTURE);
        if (R_SUCCEEDED(rc)) {
            rc = NDMU_LockState();
            if (R_FAILED(rc))
                NDMU_LeaveExclusiveState();
        }
        if (R_FAILED(rc))
            ndmuExit();
    }
    wifi_held = R_SUCCEEDED(rc);
    if (wifi_held)
        snprintf(text, sizeof text, "Wi-Fi held for a shut lid\n");
    else
        snprintf(text, sizeof text, "Wi-Fi not held for a shut lid: 0x%08lx\n", (unsigned long) rc);
    mp_native_log(text);
}

static void release_wifi(void)
{
    if (!wifi_held)
        return;
    NDMU_UnlockState();
    NDMU_LeaveExclusiveState();
    ndmuExit();
    wifi_held = 0;
}

void mp_native_keep_awake(unsigned who, unsigned on)
{
    unsigned now = on ? awake | who : awake & ~who;
    /* Before sleep is allowed: that may suspend the console at once. */
    if ((now ^ awake) & MP_AWAKE_ONLINE) {
        if (now & MP_AWAKE_ONLINE)
            hold_wifi();
        else
            release_wifi();
    }
    if (!now != !awake)
        aptSetSleepAllowed(!now);
    awake = now;
}

/* libctru's APT thread refuses the press, so this holds while the engine waits. */
int mp_native_refuse_home(unsigned on)
{
    if (!on != !home_refused) {
        home_refused = on;
        aptSetHomeAllowed(!on);
        aptCheckHomePressRejected(); /* forget one from before */
        return 0;
    }
    return on && aptCheckHomePressRejected();
}

void mp_native_lid_exit(void)
{
    mp_native_refuse_home(0);
    mp_native_keep_awake(awake, 0);
    if (ptmu > 0)
        ptmuExit();
    ptmu = 0;
}
