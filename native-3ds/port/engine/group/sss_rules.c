/* Group play on the stage select: the rules (group_rules.h). The scene's side is tools/group_edits/group_css.py
 * (SSS_CODE) and port/engine/group/group.c (entering and leaving). */
#include <group_rules.h>

int gr_sss_picker(int lobby_picker)
{
    return lobby_picker < 4 ? lobby_picker : -1;
}

int gr_sss_cursor(int group, int stage_sel, int picker, int me)
{
    if (!group || picker < 0 || picker == me) {
        return GR_SSS_CURSOR_OWN;
    }
    return gr_sss_host_picks(1, stage_sel) ? GR_SSS_CURSOR_NONE : GR_SSS_CURSOR_WATCH;
}

int gr_sss_cursor_pack(float v, float limit)
{
    if (v < -limit) {
        v = -limit;
    } else if (v > limit) {
        v = limit;
    }
    return 1 + (int) ((v + limit) * 254.0f / (2.0f * limit) + 0.5f);
}

int gr_sss_cursor_unpack(int packed, float limit, float *out)
{
    if (packed < 1 || packed > 255) {
        return 0;
    }
    *out = (float) (packed - 1) * (2.0f * limit) / 254.0f - limit;
    return 1;
}

float gr_sss_cursor_follow(float at, float target)
{
    float d = target - at;
    if (d > -0.05f && d < 0.05f) {
        return target;
    }
    return at + 0.5f * d;
}

int gr_sss_hover(int cursor, int icon, int unlock, int selected)
{
    if (unlock != 0) {
        return icon;
    }
    return cursor == GR_SSS_CURSOR_WATCH ? GR_SSS_ICONS : selected;
}

int gr_sss_random_to_host(int group, int lob_ok, int host)
{
    return group && lob_ok && !host;
}

int gr_sss_frame(const GrSssIn *in, GrSssOut *out)
{
    out->stage = 0;
    out->set_stage = 0;
    out->remote = 0;
    if (in->lost) {
        return GR_SSS_LOST;
    }
    if (in->hidden >= 0) {
        /* A hidden pick's "Now loading" (30 to 90 frames, as for any pick): leave with its stage once it is over. */
        if (in->loading == 2 && in->timer == 0) {
            if (in->hidden != GR_SSS_FROM_LOBBY) {
                out->stage = in->hidden;
                out->set_stage = 1;
            } else if (in->stage_picked && in->stage != MP_GROUP_STAGE_RANDOM) {
                out->stage = in->stage;   /* else the match's block names it */
                out->set_stage = 1;
            }
            return GR_SSS_LEAVE;
        }
        return GR_SSS_NONE;
    }
    if (in->loading != 0) {
        /* our pick animates here: tell the others at once */
        return !in->remote && !in->sent ? GR_SSS_SEND : GR_SSS_NONE;
    }
    if (in->stage_picked || in->phase == 2) {
        /* someone else picked: show the same pick here */
        out->remote = 1;
        out->stage = in->stage;
        if (in->stage == MP_GROUP_STAGE_RANDOM) {
            if (in->host) {
                return in->resolving ? GR_SSS_NONE : GR_SSS_RESOLVE;   /* this save picks; shown next frame */
            }
            out->stage = GR_SSS_FROM_LOBBY;
            return GR_SSS_HIDDEN;   /* the host picks: load without a stage */
        }
        return GR_SSS_SHOW;
    }
    if (in->phase == 0) {
        out->remote = 1;
        return GR_SSS_BACK;
    }
    return GR_SSS_NONE;
}

int gr_sss_find(const int stkind[GR_SSS_ICONS], const int unlocked[GR_SSS_ICONS], int stage)
{
    int i;
    for (i = 0; i < GR_SSS_ICONS; i++) {
        if (stkind[i] == stage) {
            return unlocked[i] < 2 ? GR_SSS_LOCKED : i;
        }
    }
    return GR_SSS_UNKNOWN;
}

int gr_sss_host_picks(int host, int stage_sel)
{
    return host && (stage_sel == 1 || stage_sel == 2);
}

int gr_sss_unk_stage(int lobby_picker)
{
    return lobby_picker < 4 ? lobby_picker + 1 : 0;
}

int gr_sss_exit_sends(int sent, int remote)
{
    return !sent && !remote;
}
