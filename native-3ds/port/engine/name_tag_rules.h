/* The remembered name tags. The game keeps one for each mode, in memory: a
 * GameCube forgets them when it is switched off. Here they are also kept in
 * a file beside the save (each build has its own, as it has its own save), so
 * each mode still has its own after that.
 *
 *   kept  each mode's tag in the file. Starting a match in the mode with a
 *         tag keeps it; choosing "no tag" from the list clears it at once.
 *   door  what this player's door has, so that it comes back when the door
 *         returns to Human (the game blanks it). It starts as the mode's tag
 *         and follows every choice.
 *
 * A local wireless lobby is Versus: it has Versus' tag, on whichever port this
 * console gets, and Versus has the lobby's afterwards.
 *
 * Tags are kept as their text: an index moves when another name is
 * deleted. No game or 3DS code here
 * (tests/name_tag_tests.c). */
#ifndef MP_NAME_TAG_RULES_H
#define MP_NAME_TAG_RULES_H
#include <string.h>

#define MP_TAG_BYTES 8   /* NameTagData.namedata: up to four 2-byte characters */
#define MP_TAG_NONE 0x78 /* the game's "no tag" index; valid ones are below it */

#define MP_TAG_MODES 0x2D /* GM_COUNT */
#define MP_TAG_VERSUS 2   /* GM_VS */

typedef struct MpNameTag {
    unsigned char kept[MP_TAG_MODES][MP_TAG_BYTES]; /* all zero: none */
    unsigned char stale[MP_TAG_MODES]; /* kept is newer than the game's own memory of that mode */
    unsigned char memory[MP_TAG_MODES][MP_TAG_BYTES]; /* what the game last stored for the mode, this session */
    unsigned char door[MP_TAG_BYTES];
    int slot;     /* the mode of the last character select */
    int entering; /* a mode began: its first character select offers a tag */
} MpNameTag;

/* A name's text, zero padded; NULL is no tag. */
static inline void mp_tag_copy(unsigned char out[MP_TAG_BYTES], const char* text)
{
    int i;
    memset(out, 0, MP_TAG_BYTES);
    for (i = 0; text != NULL && i < MP_TAG_BYTES && text[i] != 0; i++) out[i] = (unsigned char) text[i];
}

/* Where a mode's tag is kept. A lobby is Versus; Multi-Man Melee's six modes
 * share one tag in the game too. */
static inline int mp_tag_slot(int mode, int lobby)
{
    return lobby ? MP_TAG_VERSUS : mode >= 0x21 && mode <= 0x26 ? 0x21 : mode;
}

/* The tag the player has on a character select about to open in this mode, when
 * the game itself has none for the mode (or is not asked, in a lobby). */
static inline const unsigned char* mp_tag_offer(const MpNameTag* t, int slot)
{
    if (!t->entering) return t->door;
    return !t->stale[slot] && t->memory[slot][0] != 0 ? t->memory[slot] : t->kept[slot];
}

/* A character select opens. memory is the tag the game has for the mode (NULL
 * for none; not looked at in a lobby). A door that was a CPU when it was stored
 * has none there, but the player's tag is still the mode's.
 * Returns 1 the first time in a mode: t->door is then the tag to offer. Later
 * ones show what the game has. */
static inline int mp_tag_enter(MpNameTag* t, int slot, int lobby, const char* memory)
{
    const unsigned char* offer = mp_tag_offer(t, slot);
    t->slot = slot;
    if (!t->entering) return 0;
    t->entering = 0;
    if (memory != NULL && !lobby && !t->stale[slot]) mp_tag_copy(t->door, memory);
    else memcpy(t->door, offer, MP_TAG_BYTES);
    return 1;
}

/* It closes, other than by holding B: the game stores its doors, so its memory
 * of the mode is the newest again. A lobby's are not Versus' doors. */
static inline void mp_tag_stored(MpNameTag* t, int lobby)
{
    if (lobby) return;
    t->stale[t->slot] = 0;
    memcpy(t->memory[t->slot], t->door, MP_TAG_BYTES);
}

static inline int mp_tag_keep(MpNameTag* t, const unsigned char tag[MP_TAG_BYTES])
{
    if (memcmp(t->kept[t->slot], tag, MP_TAG_BYTES) == 0) return 0;
    memcpy(t->kept[t->slot], tag, MP_TAG_BYTES);
    return 1;
}

/* The player chose a tag, or NULL for none. Returns 1 when kept changed. */
static inline int mp_tag_picked(MpNameTag* t, const char* text)
{
    mp_tag_copy(t->door, text);
    if (t->door[0] != 0) return 0;
    t->stale[t->slot] = 1;
    return mp_tag_keep(t, t->door);
}

/* A match began in the last character select's mode (slot; a challenger's or
 * Tournament's is another and has none) with this tag on the player; NULL (no
 * tag) changes nothing. Returns 1 when kept changed. */
static inline int mp_tag_played(MpNameTag* t, int slot, int lobby, const char* text)
{
    unsigned char now[MP_TAG_BYTES];
    mp_tag_copy(now, text);
    if (now[0] == 0 || slot != t->slot) return 0;
    t->stale[slot] = lobby != 0;
    return mp_tag_keep(t, now);
}

/* The player deletes the name: as in the game, every mode that had it has none
 * from then on, also if the same name is made again. Returns 1 for a slot
 * whose kept tag changed. */
static inline int mp_tag_deleted(MpNameTag* t, int slot, const char* text)
{
    unsigned char name[MP_TAG_BYTES];
    int had;
    mp_tag_copy(name, text);
    if (name[0] == 0) return 0;
    if (memcmp(t->door, name, MP_TAG_BYTES) == 0) memset(t->door, 0, MP_TAG_BYTES);
    had = memcmp(t->kept[slot], name, MP_TAG_BYTES) == 0 ||
          (!t->stale[slot] && memcmp(t->memory[slot], name, MP_TAG_BYTES) == 0);
    if (memcmp(t->memory[slot], name, MP_TAG_BYTES) == 0) memset(t->memory[slot], 0, MP_TAG_BYTES);
    if (!had || t->kept[slot][0] == 0) return 0;
    memset(t->kept[slot], 0, MP_TAG_BYTES);
    return 1;
}

/* The port (0..3) whose door a one-player character select is for, else -1 (four
 * doors). Only the type tells: one_p_port, its port + 1, stays set from
 * Home-Run Contest or Slippi's when a four-door one opens in the same data. */
static inline int mp_tag_one_player(int match_type, int one_p_port)
{
    return match_type >= 0xB && one_p_port >= 1 && one_p_port <= 4 ? one_p_port - 1 : -1;
}

/* Does this player's match count as started with their tag? Lobby matches run
 * on Slippi's online code (online is 1 for them too) and count; Slippi's own
 * online matches and replays do not. */
static inline int mp_tag_counts(int human, int online, int lobby, int replay)
{
    return human && !replay && (!online || lobby);
}

/* The door lost its tag: it is Human and shows none, but has one. */
static inline int mp_tag_missing(const MpNameTag* t, int human, int tag)
{
    return human && tag == MP_TAG_NONE && t->door[0] != 0;
}

/* The file has a line for each mode with a tag, "02=8260": the mode's number
 * and the tag's bytes, both in hexadecimal (the text is Shift-JIS). */
static inline void mp_tag_to_hex(const unsigned char tag[MP_TAG_BYTES], char out[MP_TAG_BYTES * 2 + 1])
{
    static const char digits[] = "0123456789abcdef";
    int i;
    for (i = 0; i < MP_TAG_BYTES && tag[i] != 0; i++) {
        out[i * 2] = digits[tag[i] >> 4];
        out[i * 2 + 1] = digits[tag[i] & 15];
    }
    out[i * 2] = 0;
}

static inline int mp_tag_digit(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

/* Anything malformed reads as no tag. */
static inline void mp_tag_from_hex(unsigned char out[MP_TAG_BYTES], const char* text)
{
    int i;
    memset(out, 0, MP_TAG_BYTES);
    for (i = 0; text[i * 2] != 0; i++) {
        int hi = mp_tag_digit(text[i * 2]), lo = hi < 0 ? -1 : mp_tag_digit(text[i * 2 + 1]);
        if (i == MP_TAG_BYTES || lo < 0 || (hi | lo) == 0) {
            memset(out, 0, MP_TAG_BYTES);
            return;
        }
        out[i] = (unsigned char) (hi << 4 | lo);
    }
}

#define MP_TAG_FILE_BYTES (MP_TAG_MODES * (MP_TAG_BYTES * 2 + 4) + 1)

/* Returns the text's length. */
static inline int mp_tags_write(unsigned char tags[MP_TAG_MODES][MP_TAG_BYTES], char out[MP_TAG_FILE_BYTES])
{
    static const char digits[] = "0123456789abcdef";
    int m, n = 0;
    for (m = 0; m < MP_TAG_MODES; m++) {
        if (tags[m][0] == 0) continue;
        out[n++] = digits[m >> 4];
        out[n++] = digits[m & 15];
        out[n++] = '=';
        mp_tag_to_hex(tags[m], out + n);
        n += (int) strlen(out + n);
        out[n++] = '\n';
    }
    out[n] = 0;
    return n;
}

/* Lines that make no sense are ignored. */
static inline void mp_tags_read(unsigned char tags[MP_TAG_MODES][MP_TAG_BYTES], const char* text)
{
    memset(tags, 0, MP_TAG_MODES * MP_TAG_BYTES);
    while (*text != 0) {
        char hex[MP_TAG_BYTES * 2 + 1];
        int n = (int) strcspn(text, "\r\n");
        int hi = mp_tag_digit(text[0]), lo = hi < 0 ? -1 : mp_tag_digit(text[1]);
        if (lo >= 0 && (hi << 4 | lo) < MP_TAG_MODES && text[2] == '=' && n - 3 < (int) sizeof hex) {
            memcpy(hex, text + 3, (size_t) (n - 3));
            hex[n - 3] = 0;
            mp_tag_from_hex(tags[hi << 4 | lo], hex);
        }
        text += n;
        text += strspn(text, "\r\n");
    }
}
#endif
