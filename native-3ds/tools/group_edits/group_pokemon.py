"""Mew and Celebi during a group match (it_279C.c).

A Poke Ball rolls 1 in 251 for each, then vanilla asks this console's save whether it may appear. Two saves can disagree,
and the match would play out differently on each console. The checks ask mp_group_mew_allowed and
mp_group_celebi_allowed instead (port/engine/group/group.c; the rule is match_rules.c): in a group match, what every
console in it allows; elsewhere, vanilla's own check.
"""

FIXES = {
    'melee/it/it_279C.c': [
        ('#include <sysdolphin/baselib/random.h>\n',
         '#include <sysdolphin/baselib/random.h>\n#include <group_engine.h>\n', 1),
        ('gm_80165084()', 'mp_group_celebi_allowed()', 2),
        ('gm_80164ABC()', 'mp_group_mew_allowed()', 2),
    ],
}
