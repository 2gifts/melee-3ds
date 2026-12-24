/* Group play during the match: the rules (group_rules.h). The scene's side is tools/group_edits/group_match.py and
 * port/engine/group/group.c (mp_group_pause_legend, mp_group_pause_shot, mp_group_shot_pad). */
#include <group_rules.h>

int gr_pause_legend_shown(int group, int me, int pauser)
{
    return !group || pauser == me;
}

int gr_rare_in_block(unsigned flags)
{
    return flags >> 1 & (GR_RARE_MEW | GR_RARE_CELEBI);
}

int gr_rare_allowed(int group, int match_rare, int which, int save)
{
    return group ? (match_rare & which) != 0 : save != 0;
}

int gr_pause_shot_allowed(int online, int group, int me, int pauser)
{
    return (!online || group) && gr_pause_legend_shown(group, me, pauser);
}

unsigned gr_shot_pad(GrShotPad* s, int saving, int frame, unsigned buttons)
{
    const unsigned quit = GR_PAD_L | GR_PAD_R | GR_PAD_A | GR_PAD_START;
    if (saving && !s->saving) {
        s->since = frame;
    }
    s->saving = saving != 0;
    s->frame = frame;
    if (!(buttons & GR_PAD_START)) {
        s->swallowed = 0;
        return buttons;
    }
    if ((buttons & quit) == quit) {
        return buttons;
    }
    if (saving) {
        s->swallowed = 1;
    }
    return s->swallowed ? buttons & ~(unsigned) GR_PAD_START : buttons;
}

int gr_shot_held(const GrShotPad* s, int delay)
{
    return s->saving && s->frame - s->since >= delay;
}
