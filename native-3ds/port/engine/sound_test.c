#include "native.h"
#include "sound_test_rules.h"

/* Sound Test with the lid shut (gameplay_mods.py): the menu reports every
 * step whether a song is started; the console side (port/3ds/sound_test.c)
 * decides about sleep. */
static unsigned lid_shut;

void mp_sound_test_frame(unsigned song)
{
    lid_shut = mp_platform_sound_test(song != MP_SOUND_TEST_NONE);
}

unsigned mp_sound_test_lid_shut(void) { return lid_shut; }

unsigned mp_sound_test_next(unsigned started, unsigned highlighted, unsigned forward)
{
    return mp_sound_test_step(started, highlighted, forward);
}
