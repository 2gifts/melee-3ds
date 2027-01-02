/* Which of Slippi's gameplay codes run in each kind of match
 * (slippi_rules.h; docs/slippi/rules.md says why). Pure, with a host test:
 * tools/test_slippi_rules.py. */
#include <slippi_rules.h>

/* Everywhere. UCF is a deliberate addition to the original game. The rest
 * keep leftover memory and undefined values out of the match, except
 * DEAD_UP_FALL and DYNAMICS: their originals depend on what was drawn, and the
 * 3DS skips draws and fighter shadows, so without them a match would not
 * reliably be the GameCube's. */
#define ALWAYS                                                                \
    (MP_SR_UCF | MP_SR_INIT_PLAYER | MP_SR_INIT_STAGE | MP_SR_STAGE_STATE |   \
     MP_SR_NANA_DET | MP_SR_PS_LIVE_VIEW | MP_SR_DEAD_UP_FALL |               \
     MP_SR_DYNAMICS |                                                         \
     MP_SR_PS_FROZEN /* follows a setting, off outside online matches */)

/* Every match between consoles: they must not disagree over a camera, a file
 * load or a held button. */
#define IN_STEP                                                               \
    (MP_SR_OFFSCREEN | MP_SR_WHISPY | MP_SR_FD_BG | MP_SR_PS_MONITOR |        \
     MP_SR_PS_LOAD | MP_SR_ONLINE_INIT)

/* Slippi's own choices about how Melee is played, and the random numbers its
 * unlocked save draws. */
#define SLIPPI_ONLY                                                           \
    (MP_SR_NEUTRAL_SPAWN | MP_SR_WOBBLE | MP_SR_FREEZE_GLITCH | MP_SR_LGL |   \
     MP_SR_MUSIC_ROLL)

volatile unsigned mp_slippi_rules_active = ALWAYS;   /* offline until a match says otherwise */

unsigned mp_slippi_rules_for(MPRulesMode mode)
{
    switch (mode) {
    case MP_RULES_SLIPPI:
    case MP_RULES_REPLAY:
        return ALWAYS | IN_STEP | SLIPPI_ONLY;
    case MP_RULES_LOCAL_WIRELESS:
        return ALWAYS | IN_STEP;
    case MP_RULES_OFFLINE:
        break;
    }
    return ALWAYS;
}
