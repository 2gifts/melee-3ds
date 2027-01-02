"""What a group match takes from the save: Mew and Celebi (it_279C.c), and a stage's other music (ground.c).

A Poke Ball rolls 1 in 251 for each, then vanilla asks this console's save whether it may appear. Some stages roll for
their other music only when the save has unlocked one fighter or trophy, or every fighter or stage, so the random number
is drawn on one console and not on another. Two saves can disagree, and the match would play out differently on each
console. Every check goes through mp_group_unlocked (port/engine/group/group.c; the rule is match_rules.c): in a group
match, what every console in it has unlocked; elsewhere, vanilla's own check.
"""


def _check(which, save, count):
    return (save, 'mp_group_unlocked(%s, %s)' % (which, save), count)


_INCLUDES = '#include <group_engine.h>\n#include <group_rules.h>\n'

FIXES = {
    'melee/it/it_279C.c': [
        ('#include <sysdolphin/baselib/random.h>\n',
         '#include <sysdolphin/baselib/random.h>\n' + _INCLUDES, 1),
        _check('GR_UNLOCK_CELEBI', 'gm_80165084()', 2),
        _check('GR_UNLOCK_FIGHTERS', 'gm_80164ABC()', 2),
    ],
    # Slippi's MP_SR_MUSIC_ROLL (online_rules.py) stays in front of each of these: it is off in a group.
    'melee/gr/ground.c': [
        ('#include "ground.h"\n', '#include "ground.h"\n' + _INCLUDES, 1),
        _check('GR_UNLOCK_MARTH', 'gm_IsCKindUnlocked(CKind_Mars)', 1),
        _check('GR_UNLOCK_YOUNG_LINK', 'gm_IsCKindUnlocked(CKind_CLink)', 1),
        _check('GR_UNLOCK_TROPHY', 'Toy_803048C0(0x11A)', 1),
        _check('GR_UNLOCK_FIGHTERS', 'gm_80164ABC()', 1),
        _check('GR_UNLOCK_STAGES', 'gm_80164600()', 1),
    ],
}
