/* The remembered name tag's rules (port/engine/name_tag_rules.h). */
#undef NDEBUG
#include "../port/engine/name_tag_rules.h"
#include <assert.h>
#include <stdio.h>

#define A "\x82\x60"
#define B "\x82\x61\x82\x61\x82\x61\x82\x61" /* fills all 8 bytes */

#define VS 2
#define TRAINING 0x1C
#define MULTI 0x21

static int is(const unsigned char* tag, const char* text)
{
    unsigned char want[MP_TAG_BYTES];
    mp_tag_copy(want, text);
    return memcmp(tag, want, MP_TAG_BYTES) == 0;
}

int main(void)
{
    MpNameTag t;
    unsigned char tag[MP_TAG_BYTES];
    char hex[MP_TAG_BYTES * 2 + 1];
    memset(&t, 0, sizeof t);

    /* nothing kept: nothing offered or put back */
    t.entering = 1;
    assert(mp_tag_enter(&t, VS, 0, NULL) && !mp_tag_missing(&t, 1, MP_TAG_NONE));

    /* a choice is kept by starting a match, once; without a tag (a save without that name) nothing changes */
    assert(!mp_tag_picked(&t, A) && is(t.door, A) && is(t.kept[VS], NULL));
    assert(mp_tag_played(&t, VS, 0, A) && is(t.kept[VS], A) && !mp_tag_played(&t, VS, 0, A));
    assert(!mp_tag_played(&t, VS, 0, NULL) && is(t.kept[VS], A));
    assert(!mp_tag_played(&t, 0x14, 0, B) && is(t.kept[0x14], NULL) && is(t.kept[VS], A)); /* a challenger's match */

    /* the door keeps what was chosen on it, also over later visits to this mode's character select */
    assert(!mp_tag_picked(&t, B) && is(t.kept[VS], A));
    assert(!mp_tag_enter(&t, VS, 0, B) && is(t.door, B));
    assert(mp_tag_missing(&t, 1, MP_TAG_NONE));
    assert(!mp_tag_missing(&t, 0, MP_TAG_NONE) && !mp_tag_missing(&t, 1, 3));

    /* each mode its own: one never used has none; the game's own memory first, as on a GameCube */
    t.entering = 1;
    assert(mp_tag_enter(&t, MULTI, 0, NULL) && is(t.door, NULL));
    assert(!mp_tag_picked(&t, B) && mp_tag_played(&t, MULTI, 0, B));
    t.entering = 1;
    assert(mp_tag_enter(&t, VS, 0, B) && is(t.door, B));
    assert(mp_tag_slot(0x21, 0) == MULTI && mp_tag_slot(0x26, 0) == MULTI && mp_tag_slot(0x27, 0) == 0x27);

    /* the game closed and started again: only kept is left, and each mode has its own */
    {
        MpNameTag again;
        memset(&again, 0, sizeof again);
        memcpy(again.kept, t.kept, sizeof t.kept);
        t = again;
    }
    t.entering = 1;
    assert(mp_tag_enter(&t, MULTI, 0, NULL) && is(t.door, B));
    t.entering = 1;
    assert(mp_tag_enter(&t, VS, 0, NULL) && is(t.door, A));
    t.entering = 1;
    assert(mp_tag_enter(&t, TRAINING, 0, NULL) && is(t.door, NULL));

    /* a lobby is Versus, and what is played in it is Versus' tag from then on, whatever the game remembers */
    assert(mp_tag_slot(8, 1) == VS);
    t.entering = 1;
    assert(is(mp_tag_offer(&t, VS), A)); /* what the host is told before the character select opens */
    assert(mp_tag_enter(&t, VS, 1, B) && is(t.door, A));
    assert(!mp_tag_picked(&t, B) && mp_tag_played(&t, VS, 1, B));
    assert(!mp_tag_enter(&t, VS, 1, NULL) && is(t.door, B));
    assert(is(mp_tag_offer(&t, VS), B)); /* and before a later one: what its door has */
    t.entering = 1;
    assert(mp_tag_enter(&t, VS, 0, A) && is(t.door, B));
    assert(!mp_tag_picked(&t, A) && mp_tag_played(&t, VS, 0, A));
    t.entering = 1;
    assert(mp_tag_enter(&t, VS, 0, A) && is(t.door, A));

    /* a tag played in a lobby, then another chosen in Solo Versus and left with L+R+Start, which stores it */
    t.entering = 1;
    assert(mp_tag_enter(&t, VS, 1, NULL) && mp_tag_played(&t, VS, 1, B));
    mp_tag_stored(&t, 1); /* leaving the lobby's does not */
    t.entering = 1;
    assert(mp_tag_enter(&t, VS, 0, A) && is(t.door, B) && !mp_tag_picked(&t, A));
    mp_tag_stored(&t, 0);
    t.entering = 1;
    assert(mp_tag_enter(&t, VS, 0, A) && is(t.door, A));
    assert(mp_tag_played(&t, VS, 0, A));

    /* chosen in Solo Versus and stored, but not played: Versus has it, so the lobby does; not once it is deleted */
    assert(!mp_tag_picked(&t, B));
    mp_tag_stored(&t, 0);
    t.entering = 1;
    assert(mp_tag_enter(&t, VS, 1, NULL) && is(t.door, B) && is(t.kept[VS], A));
    /* ... and Solo Versus too, after that lobby or when the door was stored as a CPU: the game has none there then */
    t.entering = 1;
    assert(mp_tag_enter(&t, VS, 0, NULL) && is(t.door, B));
    {
        MpNameTag gone = t;
        mp_tag_deleted(&gone, VS, B);
        gone.entering = 1;
        assert(mp_tag_enter(&gone, VS, 1, NULL) && is(gone.door, NULL));
    }
    assert(!mp_tag_picked(&t, A) && !mp_tag_played(&t, VS, 1, A));
    t.entering = 1;
    assert(mp_tag_enter(&t, VS, 1, NULL) && is(t.door, A)); /* the lobby's match is newer */

    /* "no tag" forgets at once, in this mode only, though the game still has the old one */
    assert(mp_tag_picked(&t, NULL) && is(t.kept[VS], NULL) && is(t.kept[MULTI], B));
    assert(!mp_tag_missing(&t, 1, MP_TAG_NONE) && !mp_tag_picked(&t, NULL));
    t.entering = 1;
    assert(mp_tag_enter(&t, VS, 0, A) && is(t.door, NULL));
    /* then a choice taken to the stage select and back: the game's memory counts again */
    assert(!mp_tag_picked(&t, B));
    mp_tag_stored(&t, 0);
    t.entering = 1;
    assert(mp_tag_enter(&t, VS, 0, B) && is(t.door, B) && is(t.kept[VS], NULL));

    /* deleting a name: every mode that had it has none, also if it is made again; the others keep theirs */
    memset(&t, 0, sizeof t);
    mp_tag_copy(t.kept[VS], A);
    mp_tag_copy(t.kept[MULTI], B);
    mp_tag_copy(t.kept[TRAINING], A);
    mp_tag_copy(t.door, A);
    assert(mp_tag_deleted(&t, VS, A) && !mp_tag_deleted(&t, MULTI, A) && mp_tag_deleted(&t, TRAINING, A));
    assert(is(t.kept[VS], NULL) && is(t.kept[MULTI], B) && is(t.kept[TRAINING], NULL) && is(t.door, NULL));
    assert(!mp_tag_deleted(&t, VS, A) && !mp_tag_deleted(&t, VS, NULL) && !mp_tag_deleted(&t, MULTI, NULL));
    /* ... also when the game's memory had it and only an older one was kept */
    mp_tag_copy(t.kept[VS], A);
    t.entering = 1;
    assert(mp_tag_enter(&t, VS, 0, NULL) && !mp_tag_picked(&t, B));
    mp_tag_stored(&t, 0);
    assert(mp_tag_deleted(&t, VS, B) && is(t.kept[VS], NULL));

    /* one-player character selects by their type, not by a port left from one (Home-Run Contest, then Versus) */
    assert(mp_tag_one_player(0x10, 1) == 0 && mp_tag_one_player(0xB, 4) == 3);
    assert(mp_tag_one_player(0, 1) == -1 && mp_tag_one_player(0xA, 1) == -1);
    assert(mp_tag_one_player(0x10, 0) == -1 && mp_tag_one_player(0x10, 5) == -1);

    /* which matches count: alone and in a lobby, not Slippi online, a replay or a CPU */
    assert(mp_tag_counts(1, 0, 0, 0) && mp_tag_counts(1, 1, 1, 0));
    assert(!mp_tag_counts(1, 1, 0, 0) && !mp_tag_counts(1, 0, 0, 1) && !mp_tag_counts(0, 0, 0, 0) &&
           !mp_tag_counts(0, 1, 1, 0));

    /* a tag in the file */
    mp_tag_copy(tag, B);
    mp_tag_to_hex(tag, hex);
    assert(!strcmp(hex, "8261826182618261"));
    mp_tag_from_hex(tag, hex);
    assert(is(tag, B));
    mp_tag_from_hex(tag, "8260");
    assert(is(tag, A));
    mp_tag_copy(tag, NULL);
    mp_tag_to_hex(tag, hex);
    assert(!strcmp(hex, ""));
    mp_tag_from_hex(tag, "826");
    assert(is(tag, NULL));
    mp_tag_from_hex(tag, "82zz");
    assert(is(tag, NULL));
    mp_tag_from_hex(tag, "8200");
    assert(is(tag, NULL));
    mp_tag_from_hex(tag, "826182618261826182");
    assert(is(tag, NULL));
    /* the whole file, full and empty, and with lines that are not ours */
    {
        unsigned char tags[MP_TAG_MODES][MP_TAG_BYTES], back[MP_TAG_MODES][MP_TAG_BYTES];
        char text[MP_TAG_FILE_BYTES];
        int m;
        for (m = 0; m < MP_TAG_MODES; m++) mp_tag_copy(tags[m], B);
        assert(mp_tags_write(tags, text) == MP_TAG_FILE_BYTES - 1);
        mp_tags_read(back, text);
        assert(!memcmp(tags, back, sizeof tags));
        memset(tags, 0, sizeof tags);
        assert(mp_tags_write(tags, text) == 0);
        mp_tags_read(back, text);
        assert(!memcmp(tags, back, sizeof tags));
        mp_tag_copy(tags[VS], A);
        mp_tag_copy(tags[MULTI], B);
        mp_tags_write(tags, text);
        assert(!strcmp(text, "02=8260\n21=8261826182618261\n"));
        mp_tags_read(back, "\n2\n02=8260\r\nff=8260\n03\n03=826182618261826182618261\nx=1\n21=8261826182618261");
        assert(!memcmp(tags, back, sizeof tags));
    }
    puts("name tag: ok");
    return 0;
}
