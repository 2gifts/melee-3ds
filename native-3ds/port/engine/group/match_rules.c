/* Group play during the match: the rules (group_rules.h). The scene's side is tools/group_edits/group_match.py and
 * port/engine/group/group.c (mp_group_pause_legend). */
#include <group_rules.h>

int gr_pause_legend_shown(int group, int me, int pauser)
{
    return !group || pauser == me;
}
