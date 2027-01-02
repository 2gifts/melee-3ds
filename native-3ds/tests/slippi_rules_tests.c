/* Which gameplay codes run in each kind of match
 * (port/engine/slippi/rules_by_mode.c). Run by tools/test_slippi_rules.py. */
#include <slippi_rules.h>
#include <stdio.h>

/* One row per code; a code added to slippi_rules.h needs one here. */
static const struct {
    const char* name;
    unsigned bit;
    int slippi, local, offline;
} table[] = {
#define ROW(code, slippi, local, offline) { #code, MP_SR_##code, slippi, local, offline }
    ROW(UCF,           1, 1, 1),
    ROW(NEUTRAL_SPAWN, 1, 0, 0),
    ROW(FREEZE_GLITCH, 1, 0, 0),
    ROW(WOBBLE,        1, 0, 0),
    ROW(LGL,           1, 0, 0),
    ROW(MUSIC_ROLL,    1, 0, 0),
    ROW(OFFSCREEN,     1, 1, 0),
    ROW(WHISPY,        1, 1, 0),
    ROW(FD_BG,         1, 1, 0),
    ROW(PS_MONITOR,    1, 1, 0),
    ROW(PS_LOAD,       1, 1, 0),
    ROW(ONLINE_INIT,   1, 1, 0),
    ROW(INIT_PLAYER,   1, 1, 1),
    ROW(INIT_STAGE,    1, 1, 1),
    ROW(STAGE_STATE,   1, 1, 1),
    ROW(NANA_DET,      1, 1, 1),
    ROW(PS_FROZEN,     1, 1, 1),
    ROW(PS_LIVE_VIEW,  1, 1, 1),
    ROW(DEAD_UP_FALL,  1, 1, 1),
    ROW(DYNAMICS,      1, 1, 1),
};

static int failures;

static void check(const char* mode, const char* name, unsigned rules, unsigned bit, int want)
{
    if (((rules & bit) != 0) != want) {
        printf("slippi_rules: FAIL %s: %s should be %s\n", mode, name, want ? "on" : "off");
        ++failures;
    }
}

int main(void)
{
    unsigned i, known = 0;
    if (mp_slippi_rules_active != mp_slippi_rules_for(MP_RULES_OFFLINE)) {
        printf("slippi_rules: FAIL the console does not start with the offline codes\n");
        ++failures;
    }
    for (i = 0; i < sizeof table / sizeof table[0]; i++) {
        known |= table[i].bit;
        check("Slippi", table[i].name, mp_slippi_rules_for(MP_RULES_SLIPPI), table[i].bit, table[i].slippi);
        check("replay", table[i].name, mp_slippi_rules_for(MP_RULES_REPLAY), table[i].bit, table[i].slippi);
        check("local wireless", table[i].name, mp_slippi_rules_for(MP_RULES_LOCAL_WIRELESS), table[i].bit, table[i].local);
        check("offline", table[i].name, mp_slippi_rules_for(MP_RULES_OFFLINE), table[i].bit, table[i].offline);
    }
    /* Slippi runs every code there is, and no set holds an unknown one. */
    if (known != MP_SR_ALL || mp_slippi_rules_for(MP_RULES_SLIPPI) != MP_SR_ALL) {
        printf("slippi_rules: FAIL codes %05X, in this table %05X, in Slippi matches %05X\n", MP_SR_ALL, known,
               mp_slippi_rules_for(MP_RULES_SLIPPI));
        ++failures;
    }
    if (failures == 0) {
        printf("Slippi gameplay codes: %u codes in 4 kinds of match passed.\n", i);
    }
    return failures != 0;
}
