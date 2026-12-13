"""The pause screen during a group match (gmpause.c).

Only the port that paused can end the match (L+R+A+Start) or retry (Z): gmvs.c reads those from the pauser's pad
alone. Every console draws vanilla's pause legend, so on the others it would offer buttons that do nothing there. In a
group, the L+R+A+Start and Z legends show only on the console whose port paused (mp_group_pause_legend,
port/engine/group/group.c; the rule is match_rules.c). It is asked each time the legend is drawn, so when a dropped
pauser's pause is released for it and another player pauses, that player's console is the one that shows them. The
frame in the pauser's colour and the camera stick stay on every console.
"""

FIXES = {
    'melee/gm/gmpause.c': [
        ('#include <sysdolphin/baselib/jobj.h>\n',
         '#include <sysdolphin/baselib/jobj.h>\n#include <group_engine.h>\n', 1),
        ('        if (flag & 1) {\n',
         '        if ((flag & 1) && mp_group_pause_legend(slot)) {\n', 1),
        ('        if (flag & 2) {\n',
         '        if ((flag & 2) && mp_group_pause_legend(slot)) {\n', 1),
    ],
}
