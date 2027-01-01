/* The remembered name tags. Each mode keeps its own, as on a GameCube, and here
 * also after the game is closed (each build its own). The tag comes back on the player's door after
 * CPU or closed, and in a lobby goes on whichever port this console has. The
 * rules are in name_tag_rules.h. */
#include "name_tag_rules.h"
#include <group_engine.h>
#include <melee/gm/gm_1A3F.h>
#include <melee/gm/types.h>
#include <melee/mn/mnname.h>
#include <melee/mn/types.h>
#include <name_tag.h>
#include <slippi_engine.h>

void mp_platform_name_tag_load(unsigned char (*tags)[MP_TAG_BYTES]);
void mp_platform_name_tag_save(int slot, const unsigned char* tag);

STATIC_ASSERT(MP_TAG_MODES == GM_COUNT && MP_TAG_VERSUS == GM_VS && GM_10MAN_VS == 0x21 && GM_CRUEL_VS == 0x26);

static MpNameTag state;
static int loaded;

static MpNameTag* get(void)
{
    if (!loaded) {
        loaded = 1;
        mp_platform_name_tag_load(state.kept);
    }
    return &state;
}

static int slot_now(void) { return mp_tag_slot(gm_GetCurrentGameMode(), mp_group_mode()); }

static void save(void) { mp_platform_name_tag_save(state.slot, state.kept[state.slot]); }

static const char* text_of(int tag)
{
    return tag >= 0 && tag < MP_TAG_NONE ? GetNameText(tag) : NULL;
}

/* This save's index of a tag (MP_TAG_BYTES); MP_TAG_NONE when it has no such name. */
int mp_name_tag_index(const unsigned char* tag)
{
    int i;
    if (tag[0] == 0) return MP_TAG_NONE;
    for (i = 0; i < MP_TAG_NONE; i++) {
        unsigned char name[MP_TAG_BYTES];
        mp_tag_copy(name, text_of(i));
        if (memcmp(name, tag, MP_TAG_BYTES) == 0) return i;
    }
    return MP_TAG_NONE;
}

int mp_name_tag_offer(void) { return mp_name_tag_index(mp_tag_offer(get(), slot_now())); }

void mp_name_tag_mode(void) { get()->entering = 1; }

void mp_name_tag_css(struct CSSData* css)
{
    int i, one = mp_tag_one_player(css->match_type, css->unk_0x0);
    int lobby = mp_group_mode();
    if (mp_slippi_css_online()) return;
    if (!mp_tag_enter(get(), slot_now(), lobby, text_of(css->vs.start.players[one >= 0 ? one : 0].nametag))) return;
    /* A lobby's doors come from the host: what an earlier lobby left here, on
     * whichever port that was, is not this one's. */
    for (i = 0; lobby && i < 4; i++) css->vs.start.players[i].nametag = MP_TAG_NONE;
    /* With four doors mp_name_tag_restore gives this player's its tag once the
     * doors are up, if it is Human; the game's own, if any, may be an old one. */
    if (one >= 0) css->vs.start.players[one].nametag = (u8) mp_name_tag_index(state.door);
    else if (!lobby) css->vs.start.players[0].nametag = MP_TAG_NONE;
}

void mp_name_tag_css_exit(int back)
{
    if (!back && !mp_slippi_css_online()) mp_tag_stored(get(), mp_group_mode());
}

void mp_name_tag_picked(int tag)
{
    if (mp_tag_picked(get(), text_of(tag))) save();
}

/* Other consoles' players in a group carry no index, so only ours counts. */
void mp_name_tag_played(int human, int tag)
{
    if (!mp_tag_counts(human, mp_slippi_online_active(), mp_group_in_match(), mp_slippi_replay_on())) return;
    if (mp_tag_played(get(), slot_now(), mp_group_mode(), text_of(tag))) save();
}

int mp_name_tag_restore(int human, int tag)
{
    int found;
    if (!mp_tag_missing(get(), human, tag)) return -1;
    found = mp_name_tag_index(state.door);
    return found == MP_TAG_NONE ? -1 : found;
}

void mp_name_tag_deleted(int tag)
{
    const char* text = text_of(tag);
    int i;
    for (i = 0; i < MP_TAG_MODES; i++)
        if (mp_tag_deleted(get(), i, text)) mp_platform_name_tag_save(i, state.kept[i]);
}

/* Erase Data, everything: the game forgets every mode's tag with the names. */
void mp_name_tag_erased(void)
{
    static const unsigned char none[MP_TAG_BYTES];
    int i;
    get();
    for (i = 0; i < MP_TAG_MODES; i++)
        if (state.kept[i][0] != 0) mp_platform_name_tag_save(i, none);
    memset(&state, 0, sizeof state);
}
