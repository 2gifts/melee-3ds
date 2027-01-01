/* The Melee lobby of a local wireless group: see group_lobby.h. Pure logic, no I/O, so the PC tests drive it directly
 * (tests/group_lobby_tests.c). */
#include "group_lobby.h"
#include <string.h>

/* The game info block a group match starts from: the same bytes as the Slippi Direct template
 * (port/3ds/slippi/slippi_bridge.c, CEXISlippi::prepareOnlineMatchState's static block: "a VS match with P1 Red Falco vs
 * P2 Red Bowser vs P3 Young Link vs P4 Young Link on Battlefield", bytes 8 and 9 zero as in Slippi Ishiiruka). A copy, so
 * the Slippi code stays as it is; lobby_build_block rewrites every field a group match depends on. */
static const unsigned char block_template[0x138] = {
    0x32, 0x01, 0x86, 0x4C, 0xC3, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x6E, 0x00,
    0x1F, 0x00, 0x00, 0x01, 0xE0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x3F,
    0x80, 0x00, 0x00, 0x3F, 0x80, 0x00, 0x00, 0x3F, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x14, 0x00, 0x04, 0x01, 0x00, 0x00, 0x00, 0x00, 0x09,
    0x00, 0x78, 0x00, 0xC0, 0x00, 0x04, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x3F, 0x80, 0x00, 0x00, 0x3F, 0x80, 0x00, 0x00, 0x3F, 0x80, 0x00, 0x00, 0x05, 0x00, 0x04,
    0x01, 0x00, 0x01, 0x00, 0x00, 0x09, 0x00, 0x78, 0x00, 0xC0, 0x00, 0x04, 0x01, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x3F, 0x80, 0x00, 0x00, 0x3F, 0x80, 0x00, 0x00, 0x3F,
    0x80, 0x00, 0x00, 0x15, 0x03, 0x04, 0x00, 0x00, 0xFF, 0x00, 0x00, 0x09, 0x00, 0x78, 0x00,
    0xC0, 0x00, 0x04, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x3F, 0x80, 0x00,
    0x00, 0x3F, 0x80, 0x00, 0x00, 0x3F, 0x80, 0x00, 0x00, 0x15, 0x03, 0x04, 0x00, 0x00, 0xFF,
    0x00, 0x00, 0x09, 0x00, 0x78, 0x00, 0xC0, 0x00, 0x04, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x3F, 0x80, 0x00, 0x00, 0x3F, 0x80, 0x00, 0x00, 0x3F, 0x80, 0x00, 0x00,
    0x21, 0x03, 0x04, 0x00, 0x00, 0xFF, 0x00, 0x00, 0x09, 0x00, 0x78, 0x00, 0x40, 0x00, 0x04,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x3F, 0x80, 0x00, 0x00, 0x3F, 0x80,
    0x00, 0x00, 0x3F, 0x80, 0x00, 0x00, 0x21, 0x03, 0x04, 0x00, 0x00, 0xFF, 0x00, 0x00, 0x09,
    0x00, 0x78, 0x00, 0x40, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x3F, 0x80, 0x00, 0x00, 0x3F, 0x80, 0x00, 0x00, 0x3F, 0x80, 0x00, 0x00,
};

#define BLOB_ID 0x4E             /* 0x4E: the Stage Selection rule and the stage picker */
#define BLOB_HEADER (18 + LOBBY_MELEE_RULES)
#define SLOT_BYTES 15
#define MAX_FIGHTER 0x19            /* external character ids 0..0x19 (Melee's 26 fighters) */
#define DEFAULT_CPU_LEVEL 3         /* the level a dropped console's fighter plays at (online.c take_over_slot) */

/* ---- the wire ---- */

/* The status section follows the doors: valid, timer, seconds (u16), then per port kind, stocks, damage (u16), fighter,
 * costume. An older or
 * shorter blob without it decodes as "no status". */
#define STATUS_PORT 6
#define STATUS_BYTES (4 + STATUS_PORT * LOBBY_SLOTS)
/* Then the results section: played, ready, advance, and each port's stars. A blob without it decodes as all zero. */
#define RESULTS_BYTES (3 + LOBBY_SLOTS)
/* Then the busy reasons, a nibble per port (ports 0 and 1 in the first byte, low nibble first). */
#define WHY_BYTES 2
/* Then the stage select: the host's Stage Selection rule and the stage picker. */
#define SSS_BYTES 2
/* Then the consoles that left the running match: a mask, and for each bit in it, the name's length and bytes. A name
 * that does not fit (more than two long names) is left out with its bit. */

static int put_status(const lobby_status *st, uint8_t *out, int cap)
{
    if (cap < STATUS_BYTES) return 0;
    out[0] = st->valid ? 1 : 0;
    out[1] = st->timer;
    out[2] = (uint8_t)(st->seconds >> 8);
    out[3] = (uint8_t)st->seconds;
    for (int i = 0; i < LOBBY_SLOTS; ++i) {
        uint8_t *p = out + 4 + STATUS_PORT * i;
        p[0] = st->port[i].kind; p[1] = st->port[i].stocks;
        p[2] = (uint8_t)(st->port[i].damage >> 8); p[3] = (uint8_t)st->port[i].damage;
        p[4] = st->port[i].fighter; p[5] = st->port[i].costume;
    }
    return STATUS_BYTES;
}

static void get_status(lobby_status *st, const uint8_t *in, int len)
{
    memset(st, 0, sizeof(*st));
    if (len < STATUS_BYTES || !in[0]) return;
    st->valid = 1;
    st->timer = in[1] ? 1 : 0;
    st->seconds = (uint16_t)((in[2] << 8) | in[3]);
    for (int i = 0; i < LOBBY_SLOTS; ++i) {
        const uint8_t *p = in + 4 + STATUS_PORT * i;
        st->port[i].kind = p[0] > 3 ? 3 : p[0];
        st->port[i].stocks = p[1];
        st->port[i].damage = (uint16_t)((p[2] << 8) | p[3]);
        st->port[i].fighter = p[4] > MAX_FIGHTER ? 0 : p[4];
        st->port[i].costume = p[5] > 5 ? 0 : p[5];
    }
}

int lobby_encode(const lobby_state *s, uint8_t *out, int cap)
{
    const int need = BLOB_HEADER + SLOT_BYTES * LOBBY_SLOTS;
    if (cap < need) return 0;
    out[0] = BLOB_ID;
    out[1] = s->phase;
    out[2] = s->starter;
    out[3] = s->mode;
    out[4] = (uint8_t)((s->rules.time_mode & 1) | (s->rules.teams & 1) << 1 | (s->rules.friendly_fire & 1) << 2 |
                       (s->busy & 0xF) << 3);
    out[5] = s->rules.stocks;
    out[6] = s->rules.minutes;
    out[7] = s->rules.items;
    out[8] = (uint8_t)(s->stage >> 8);
    out[9] = (uint8_t)s->stage;
    out[10] = s->stage_picked;
    out[11] = s->alt_stage;
    out[12] = s->rules.melee_valid ? 1 : 0;
    out[13] = s->rules.mode;
    out[14] = s->rules.time_limit;
    out[15] = s->rules.stock_count;
    out[16] = s->rules.stock_time_limit;
    out[17] = s->rules.handicap;
    memcpy(out + 18, s->rules.melee, LOBBY_MELEE_RULES);
    for (int i = 0; i < LOBBY_SLOTS; ++i) {
        uint8_t *p = out + BLOB_HEADER + SLOT_BYTES * i;
        const lobby_slot *l = &s->slot[i];
        p[0] = l->kind; p[1] = l->fighter; p[2] = l->color; p[3] = l->team; p[4] = l->level; p[5] = l->chosen;
        memcpy(p + 6, l->tag, LOBBY_TAG_BYTES);
        p[14] = l->handicap;
    }
    int n = need + put_status(&s->status, out + need, cap - need);
    if (n != need + STATUS_BYTES || cap - n < RESULTS_BYTES) return n;
    out[n] = (uint8_t)((s->played & 0xF) | (s->in_use & 0xF) << 4);   /* the high nibble: the doors in use */
    out[n + 1] = s->ready & 0xF;
    out[n + 2] = s->advance;
    memcpy(out + n + 3, s->stars, LOBBY_SLOTS);
    n += RESULTS_BYTES;
    if (cap - n < WHY_BYTES) return n;
    out[n] = (uint8_t)((s->busy_why[0] & 0xF) | (s->busy_why[1] & 0xF) << 4);
    out[n + 1] = (uint8_t)((s->busy_why[2] & 0xF) | (s->busy_why[3] & 0xF) << 4);
    n += WHY_BYTES;
    if (cap - n < SSS_BYTES) return n;
    out[n] = s->rules.stage_sel;
    out[n + 1] = s->sss_picker;
    n += SSS_BYTES;
    if (cap - n < 1) return n;
    int mask_at = n++;
    uint8_t gone = 0;
    for (int i = 0; i < LOBBY_SLOTS; ++i) {
        if (!(s->gone >> i & 1)) continue;
        int len = (int)strnlen(s->gone_name[i], LOBBY_NAME_BYTES - 1);
        if (cap - n < 1 + len) continue;
        out[n] = (uint8_t)len;
        memcpy(out + n + 1, s->gone_name[i], (size_t)len);
        n += 1 + len;
        gone |= (uint8_t)(1u << i);
    }
    out[mask_at] = gone;
    return n;
}

/* Clamp a received slot to values the game can show. */
static void sanitize_slot(lobby_slot *l)
{
    if (l->kind > LOBBY_EMPTY) l->kind = LOBBY_EMPTY;
    if (l->fighter > MAX_FIGHTER) { l->fighter = 0; l->chosen = 0; }
    if (l->team > 2) l->team = 0;
    if (l->level < 1 || l->level > 9) l->level = DEFAULT_CPU_LEVEL;
    l->chosen = l->chosen > 3 ? 0 : l->chosen;   /* 2: the token is held over a fighter (a preview), 3: held over nothing */
    if (l->handicap > 9) l->handicap = 0;
    if (l->kind == LOBBY_EMPTY) { l->chosen = 0; l->handicap = 0; }
}

int lobby_decode(lobby_state *s, const uint8_t *in, int len)
{
    if (len < BLOB_HEADER + SLOT_BYTES * LOBBY_SLOTS || in[0] != BLOB_ID) return -1;
    memset(s, 0, sizeof(*s));
    s->phase = in[1] > LOBBY_RESULTS ? LOBBY_CSS : in[1];
    s->starter = in[2] & 3;
    s->mode = in[3] ? 1 : 0;
    s->rules.time_mode = in[4] & 1;
    s->rules.teams = (in[4] >> 1) & 1;
    s->rules.friendly_fire = (in[4] >> 2) & 1;
    s->busy = (in[4] >> 3) & 0xF;
    s->rules.stocks = in[5];
    s->rules.minutes = in[6];
    s->rules.items = in[7];
    s->stage = (uint16_t)((in[8] << 8) | in[9]);
    s->stage_picked = in[10] ? 1 : 0;
    s->alt_stage = in[11];
    s->rules.melee_valid = in[12] ? 1 : 0;
    s->rules.mode = in[13] > 3 ? 1 : in[13];
    s->rules.time_limit = in[14];
    s->rules.stock_count = in[15];
    s->rules.stock_time_limit = in[16];
    s->rules.handicap = in[17] > 2 ? 0 : in[17];
    memcpy(s->rules.melee, in + 18, LOBBY_MELEE_RULES);
    for (int i = 0; i < LOBBY_SLOTS; ++i) {
        const uint8_t *p = in + BLOB_HEADER + SLOT_BYTES * i;
        lobby_slot *l = &s->slot[i];
        l->kind = p[0]; l->fighter = p[1]; l->color = p[2]; l->team = p[3]; l->level = p[4]; l->chosen = p[5];
        memcpy(l->tag, p + 6, LOBBY_TAG_BYTES);
        l->handicap = p[14];
        sanitize_slot(l);
    }
    const int doors_end = BLOB_HEADER + SLOT_BYTES * LOBBY_SLOTS;
    get_status(&s->status, in + doors_end, len - doors_end);
    const int results_at = doors_end + STATUS_BYTES;
    if (len >= results_at + RESULTS_BYTES) {
        s->played = in[results_at] & 0xF;
        s->in_use = in[results_at] >> 4;
        s->ready = in[results_at + 1] & 0xF;
        s->advance = in[results_at + 2] > 2 ? 2 : in[results_at + 2];
        memcpy(s->stars, in + results_at + 3, LOBBY_SLOTS);
    }
    const int why_at = results_at + RESULTS_BYTES;
    for (int i = 0; i < LOBBY_SLOTS; ++i) {
        uint8_t w = len >= why_at + WHY_BYTES ? (uint8_t)(in[why_at + i / 2] >> (i % 2 * 4) & 0xF) : 0;
        if (w > LOBBY_BUSY_MAX) w = LOBBY_BUSY_SLIDER;
        if (!(s->busy >> i & 1)) w = 0;
        else if (!w) w = LOBBY_BUSY_SLIDER;               /* busy with no reason: a slider, as before */
        s->busy_why[i] = w;
    }
    int at = why_at + WHY_BYTES;
    s->sss_picker = LOBBY_PICK_ANY;
    if (len >= at + SSS_BYTES) {
        s->rules.stage_sel = in[at] > LOBBY_SSS_LOSER ? LOBBY_SSS_ANY : in[at];
        s->sss_picker = in[at + 1] < LOBBY_SLOTS ? in[at + 1] : LOBBY_PICK_ANY;
    }
    at += SSS_BYTES;
    if (len >= at + 1) {
        uint8_t mask = in[at++] & 0xF;
        for (int i = 0; i < LOBBY_SLOTS; ++i) {
            if (!(mask >> i & 1)) continue;
            if (at >= len || in[at] >= LOBBY_NAME_BYTES || at + 1 + in[at] > len) break;   /* cut short: keep what came */
            memcpy(s->gone_name[i], in + at + 1, in[at]);
            s->gone |= (uint8_t)(1u << i);
            at += 1 + in[at];
        }
    }
    return 0;
}

/* ---- the beacon ---- */

#define BEACON_ID 'B'
#define BEACON_VERSION 1
#define BEACON_HEAD 4

uint16_t lobby_crc16(const uint8_t *data, int len)
{
    uint32_t crc = 0;
    for (int i = 0; i < len; ++i) {
        for (int b = 0; b < 8; ++b) crc = (crc & 0x8000) ? ((0x1021 ^ (crc << 1)) & 0xFFFF) : ((crc << 1) & 0xFFFF);
        crc ^= data[i];
    }
    return (uint16_t)crc;
}

int lobby_mii_ok(const uint8_t *mii)
{
    int any = 0;
    for (int i = 0; i < LOBBY_MII_BYTES - 2; ++i) any |= mii[i];
    return any && lobby_crc16(mii, LOBBY_MII_BYTES) == 0;
}

void lobby_mii_seal(uint8_t *mii)
{
    mii[LOBBY_MII_BYTES - 2] = mii[LOBBY_MII_BYTES - 1] = 0;
    uint16_t crc = lobby_crc16(mii, LOBBY_MII_BYTES);
    mii[LOBBY_MII_BYTES - 2] = (uint8_t)(crc >> 8);
    mii[LOBBY_MII_BYTES - 1] = (uint8_t)crc;
}

int lobby_encode_beacon(const lobby_state *s, const uint8_t *mii, uint8_t *out, int cap)
{
    int need = BEACON_HEAD + 4 * LOBBY_SLOTS + (mii ? LOBBY_MII_BYTES : 0);
    if (cap < need) return 0;
    int live = (s->phase == LOBBY_MATCH || s->phase == LOBBY_RESULTS) && s->status.valid;
    out[0] = BEACON_ID;
    out[1] = BEACON_VERSION;
    out[2] = s->phase;
    out[3] = (uint8_t)((mii ? 1 : 0) | (s->rules.teams ? 2 : 0));
    for (int i = 0; i < LOBBY_SLOTS; ++i) {
        const lobby_slot *l = &s->slot[i];
        uint8_t *p = out + BEACON_HEAD + 4 * i;
        uint8_t kind = l->kind, fighter = l->fighter, costume = l->color, chosen = l->chosen;
        if (live && s->status.port[i].kind != 3) {   /* the match as it shows now: Zelda <-> Sheik, a dropped console's CPU */
            kind = s->status.port[i].kind == 1 ? LOBBY_CPU : LOBBY_HUMAN;
            fighter = s->status.port[i].fighter;
            costume = s->status.port[i].costume;
            chosen = 1;
        }
        p[0] = (uint8_t)((kind & 3) | (l->team & 3) << 4);
        p[1] = fighter;
        p[2] = costume;
        p[3] = chosen;
    }
    if (mii) memcpy(out + BEACON_HEAD + 4 * LOBBY_SLOTS, mii, LOBBY_MII_BYTES);
    return need;
}

int lobby_decode_beacon(lobby_beacon *b, uint8_t *mii, int *has_mii, const uint8_t *in, int len)
{
    memset(b, 0, sizeof(*b));
    if (has_mii) *has_mii = 0;
    if (len < BEACON_HEAD + 4 * LOBBY_SLOTS || in[0] != BEACON_ID || in[1] != BEACON_VERSION) return -1;
    b->phase = in[2] > LOBBY_RESULTS ? LOBBY_CSS : in[2];
    b->teams = (in[3] >> 1) & 1;
    for (int i = 0; i < LOBBY_SLOTS; ++i) {
        const uint8_t *p = in + BEACON_HEAD + 4 * i;
        b->slot[i].kind = (p[0] & 3) > LOBBY_EMPTY ? LOBBY_EMPTY : (p[0] & 3);
        b->slot[i].team = (p[0] >> 4 & 3) > 2 ? 0 : (p[0] >> 4 & 3);
        b->slot[i].fighter = p[1] > MAX_FIGHTER ? 0 : p[1];
        b->slot[i].costume = p[2] > 5 ? 0 : p[2];
        b->slot[i].chosen = p[3] > 3 || p[1] > MAX_FIGHTER ? 0 : p[3];
        if (b->slot[i].kind == LOBBY_EMPTY) b->slot[i].chosen = 0;
    }
    int at = BEACON_HEAD + 4 * LOBBY_SLOTS;
    if ((in[3] & 1) && len >= at + LOBBY_MII_BYTES && mii) {
        memcpy(mii, in + at, LOBBY_MII_BYTES);
        if (lobby_mii_ok(mii)) { if (has_mii) *has_mii = 1; }
        else memset(mii, 0, LOBBY_MII_BYTES);
    }
    return 0;
}

int lobby_cmd_door(uint8_t *out, int slot, const lobby_slot *s, int base)
{
    out[0] = LCMD_DOOR; out[1] = (uint8_t)slot;
    out[2] = s->kind; out[3] = s->fighter; out[4] = s->color; out[5] = s->team; out[6] = s->level; out[7] = s->chosen;
    memcpy(out + 8, s->tag, LOBBY_TAG_BYTES);
    out[16] = s->handicap;
    out[17] = (uint8_t)(base < 0 || base > LOBBY_EMPTY + 1 ? 0 : base);
    return 18;
}
int lobby_cmd_start(uint8_t *out) { out[0] = LCMD_START; return 1; }
int lobby_cmd_stage(uint8_t *out, int stage, int alt_stage)
{
    out[0] = LCMD_STAGE; out[1] = (uint8_t)(stage >> 8); out[2] = (uint8_t)stage; out[3] = (uint8_t)alt_stage;
    return 4;
}
int lobby_cmd_back(uint8_t *out) { out[0] = LCMD_BACK; return 1; }
/* The soft reset: the same command, a second byte 1 (an older host reads only the first: a plain Back). */
int lobby_cmd_back_reset(uint8_t *out) { out[0] = LCMD_BACK; out[1] = 1; return 2; }
int lobby_cmd_busy(uint8_t *out, int busy, int doors)
{
    out[0] = LCMD_BUSY; out[1] = (uint8_t)(busy < 0 ? 0 : busy > 255 ? 255 : busy); out[2] = (uint8_t)(doors & 0xF);
    return 3;
}
int lobby_cmd_unlocks(uint8_t *out, int unlocks)
{
    out[0] = LCMD_UNLOCKS; out[1] = (uint8_t)(unlocks & LOBBY_UNLOCKS);
    return 2;
}
int lobby_cmd_tag(uint8_t *out, const uint8_t *tag, int handicap)
{
    out[0] = LCMD_TAG;
    memcpy(out + 1, tag, LOBBY_TAG_BYTES);
    out[1 + LOBBY_TAG_BYTES] = (uint8_t)(handicap >= 1 && handicap <= 9 ? handicap : 0);
    return 2 + LOBBY_TAG_BYTES;
}
int lobby_cmd_results(uint8_t *out, int ready, int advance)
{
    out[0] = LCMD_RESULTS; out[1] = ready ? 1 : 0; out[2] = (uint8_t)(advance < 0 ? 0 : advance > 2 ? 2 : advance);
    return 3;
}

/* ---- the host ---- */

static void reset_slot(lobby_slot *l, int kind)
{
    memset(l, 0, sizeof(*l));
    l->kind = (uint8_t)kind;
    l->level = DEFAULT_CPU_LEVEL;
}

static void default_rules(lobby_rules *r)
{
    memset(r, 0, sizeof(*r));
    r->stocks = 4;
    r->minutes = 8;
    r->melee_valid = 0;                                  /* the host's console sends its rules from the CSS */
}

void lobby_host_init(lobby_host *h, unsigned present)
{
    memset(h, 0, sizeof(*h));
    default_rules(&h->st.rules);
    h->st.sss_picker = LOBBY_PICK_ANY;
    h->turn = -1;
    h->loser = -1;
    h->rng = 0x2545F491u;
    for (int i = 0; i < LOBBY_SLOTS; ++i) reset_slot(&h->st.slot[i], LOBBY_EMPTY);
    h->present = 0;
    lobby_host_sync(h, present);
}

/* Joining opens no door, as plugging in a controller does not in vanilla: a closed door stays closed and a CPU stays a
 * CPU until the console's own CSS opens it (its cursor moves onto the fighters, or it clicks the door's label) and sends
 * that as an ordinary door edit. */
static int console_arrives(lobby_host *h, int i)
{
    (void)h; (void)i;
    return 0;
}

static int console_leaves(lobby_host *h, int i)
{
    lobby_slot *l = &h->st.slot[i];
    if (l->kind != LOBBY_HUMAN) return 0;
    l->kind = LOBBY_CPU;                           /* a controller unplugged: its fighter plays on as a CPU */
    l->level = DEFAULT_CPU_LEVEL;
    memset(l->tag, 0, sizeof(l->tag));             /* a CPU has no tag */
    if (l->chosen != 1) { l->kind = LOBBY_EMPTY; l->chosen = 0; }   /* nothing in the door to keep playing */
    return 1;
}

static int next_picker(const lobby_host *h, int from);

int lobby_host_sync(lobby_host *h, unsigned present)
{
    int changed = 0;
    unsigned diff = (present ^ h->present) & 0xF;
    if (!diff) return 0;
    for (int i = 0; i < LOBBY_SLOTS; ++i) {
        unsigned bit = 1u << i;
        if (!(diff & bit)) continue;
        if (!(present & bit) && (h->st.busy & bit)) { h->st.busy &= ~bit; h->st.busy_why[i] = 0; changed = 1; }   /* a stale bit would block Start */
        memset(h->own_tag[i], 0, LOBBY_TAG_BYTES);
        h->own_hc[i] = 0;
        h->own_known &= ~bit;
        h->unlocks_by[i] = 0;                             /* whoever is on this port now has not said yet */
        if (!(present & bit) && h->in_use_by[i]) changed |= lobby_host_set_in_use(h, i, 0);  /* its doors are free again */
        if (h->st.phase == LOBBY_MATCH || h->st.phase == LOBBY_RESULTS) {   /* the game owns the doors until its results end */
            /* a leave stays recorded when another console takes the port before the end: lobby_host_match_over
             * applies the leave (the old console's Human door becomes a CPU) and then the arrival, so the newcomer
             * never inherits the door of the console before it */
            if (present & bit) h->joined_in_match |= bit;
            else {
                h->left_in_match |= bit; h->joined_in_match &= ~bit;
                if (h->st.played & bit) {
                    h->left_played |= bit;                        /* whoever comes to this port now did not play */
                    if (!(h->st.gone & bit)) {                    /* the overview keeps the name of the one who left */
                        h->st.gone |= (uint8_t)bit;
                        memcpy(h->st.gone_name[i], h->played_name[i], LOBBY_NAME_BYTES);
                        changed = 1;
                    }
                }
            }
            if (h->st.phase == LOBBY_RESULTS && !(present & bit) && (h->st.played & bit) && !(h->st.ready & bit)) {
                h->st.ready |= (uint8_t)bit;      /* as an unplugged controller on vanilla's results screen */
                changed = 1;
            }
            continue;
        }
        changed |= (present & bit) ? console_arrives(h, i) : console_leaves(h, i);
    }
    h->present = present & 0xF;
    /* A console that leaves during the stage select, whoever pressed Start: its door plays on as a CPU (console_leaves)
     * and the stage select goes on. (Vanilla's stage select reads only the picker's controller: unplugged, it waits for
     * it, and L+R+Start is the only way out. A console that left is not coming back, so the pick moves on instead.) */
    if (h->st.phase == LOBBY_STAGE && h->st.sss_picker < LOBBY_SLOTS && !(present & (1u << h->st.sss_picker)) &&
        !h->st.stage_picked) {
        /* the picker left: the pick passes to the next Human port with a console, or to everyone when none is left */
        h->st.sss_picker = (uint8_t)next_picker(h, h->st.sss_picker + 1);
        changed = 1;
    }
    return changed ? LOBBY_CHANGED : 0;
}

/* The Stage Selection rule's next picker from `from` on (wrapping): a port with a console and a Human door, as vanilla's
 * pad_inline looks for a connected controller. LOBBY_PICK_ANY when there is none. */
static int next_picker(const lobby_host *h, int from)
{
    for (int k = 0; k < LOBBY_SLOTS; ++k) {
        int p = (from + k) & 3;
        if ((h->present >> p & 1) && h->st.slot[p].kind == LOBBY_HUMAN) return p;
    }
    return LOBBY_PICK_ANY;
}

/* Who picks the stage this time, by the host's Stage Selection rule (vanilla's gm_80167FC4, the host deciding). */
static int decide_picker(lobby_host *h)
{
    switch (h->st.rules.stage_sel) {
    case LOBBY_SSS_RANDOM:
    case LOBBY_SSS_ORDERED:
        return 0;                                  /* the host's stage select picks from its save at once */
    case LOBBY_SSS_TURNS: {
        int p = next_picker(h, h->turn + 1);
        if (p != LOBBY_PICK_ANY) h->turn = (int8_t)p;
        return p;
    }
    case LOBBY_SSS_LOSER:
        if (h->loser >= 0 && h->loser < LOBBY_SLOTS) return next_picker(h, h->loser);
        h->rng = h->rng * 1103515245u + 12345u;    /* the first match: a random port, then the next Human one */
        return next_picker(h, (int)(h->rng >> 16) & 3);
    default:
        return LOBBY_PICK_ANY;
    }
}

void lobby_host_set_loser(lobby_host *h, int port) { h->loser = (int8_t)(port >= 0 && port < LOBBY_SLOTS ? port : -1); }

int lobby_can_start(const lobby_state *s)
{
    int used = 0;
    unsigned teams = 0;
    for (int i = 0; i < LOBBY_SLOTS; ++i) {
        const lobby_slot *l = &s->slot[i];
        if (l->kind == LOBBY_EMPTY) continue;
        if (l->chosen != 1) return 0;
        ++used;
        teams |= 1u << (l->team % 3);
    }
    if (s->rules.teams && (teams & (teams - 1)) == 0) return 0;   /* everybody on one team */
    if (s->busy & 0xF) return 0;                                  /* someone is busy (name tags, name entry, rules, a slider) */
    return used >= 2;
}

/* owner: the edit comes from the console on this port, so its tag is that player's choice. */
static int set_door(lobby_host *h, int slot, const lobby_slot *s, int owner)
{
    lobby_slot n = *s;
    sanitize_slot(&n);
    if (n.kind != LOBBY_HUMAN) memset(n.tag, 0, sizeof(n.tag));       /* only a Human door shows a name tag */
    if (n.kind == LOBBY_HUMAN && !(h->present & (1u << slot)) && h->st.slot[slot].kind != LOBBY_HUMAN) n.kind = LOBBY_CPU;   /* no console there */
    int changed = 0;
    /* Opened (or its team changed) by another console: with its own console's tag at once. That console would put it
     * back itself, but Start can come before it does, and a match is played with the doors as they are then. */
    if (n.kind == LOBBY_HUMAN && !owner) {
        memcpy(n.tag, h->own_tag[slot], LOBBY_TAG_BYTES);
        /* Auto: the handicap is that tag's, not the CPU's. A fixed one is the door's own, whoever plays on it. */
        if (h->st.rules.handicap == 1 && h->own_hc[slot]) n.handicap = h->own_hc[slot];
    }
    if (n.kind == LOBBY_HUMAN && owner) {
        if (h->st.rules.handicap == 1) h->own_hc[slot] = n.handicap;
        else if (memcmp(h->own_tag[slot], n.tag, LOBBY_TAG_BYTES)) h->own_hc[slot] = 0;   /* not known for this tag */
        memcpy(h->own_tag[slot], n.tag, LOBBY_TAG_BYTES);
        h->own_known |= 1u << slot;
    }
    if (n.kind == LOBBY_HUMAN && (h->own_known >> slot & 1)) {
        /* Vanilla clears a port's stars when its name tag changes (and never when its controller is unplugged or plugged
         * in): compare with the port's last Human tag, so a console that leaves and comes back keeps them. Nor when a
         * door is switched to CPU and back: a tag is compared only once its own console has given it. */
        if (h->last_tag_ok[slot] && memcmp(h->last_tag[slot], n.tag, LOBBY_TAG_BYTES) && h->st.stars[slot]) {
            h->st.stars[slot] = 0;
            changed = LOBBY_CHANGED;
        }
        memcpy(h->last_tag[slot], n.tag, LOBBY_TAG_BYTES);
        h->last_tag_ok[slot] = 1;
    }
    if (!memcmp(&n, &h->st.slot[slot], sizeof(n))) return changed;
    h->st.slot[slot] = n;
    return LOBBY_CHANGED;
}

int lobby_host_set_door(lobby_host *h, int slot, const lobby_slot *s)
{
    return slot < 0 || slot >= LOBBY_SLOTS || h->st.phase != LOBBY_CSS ? 0 : set_door(h, slot, s, 1);
}

int lobby_host_start(lobby_host *h, int from)
{
    if (h->st.phase != LOBBY_CSS || !lobby_can_start(&h->st)) return 0;
    h->st.phase = LOBBY_STAGE;
    h->st.starter = (uint8_t)(from & 3);
    h->st.stage_picked = 0;
    h->st.sss_picker = (uint8_t)decide_picker(h);
    return LOBBY_CHANGED | LOBBY_STAGE_REACHED;
}

int lobby_host_pick_stage(lobby_host *h, int from, int stage, int alt_stage)
{
    if (h->st.phase != LOBBY_STAGE) return 0;
    if (h->st.stage_picked) {
        /* the host's console picking for a random pick: that stage replaces it, and the match starts */
        if (h->st.stage != LOBBY_STAGE_RANDOM || from != 0 || stage == LOBBY_STAGE_RANDOM) return 0;
    } else if (h->st.sss_picker < LOBBY_SLOTS && from != h->st.sss_picker) {
        return 0;                                  /* not this console's pick (Turns, Loser, the host's Random) */
    }
    h->st.stage = (uint16_t)stage;
    h->st.alt_stage = (uint8_t)alt_stage;
    h->st.stage_picked = 1;
    return stage == LOBBY_STAGE_RANDOM ? LOBBY_CHANGED : LOBBY_CHANGED | LOBBY_START_MATCH;
}

int lobby_host_back(lobby_host *h, int from, int reset)
{
    if (h->st.phase != LOBBY_STAGE || h->st.stage_picked) return 0;
    /* B: only the picker's, when one console picks. L+R+Start: anyone's, as vanilla reads every controller for it. */
    if (!reset && h->st.sss_picker < LOBBY_SLOTS && from != h->st.sss_picker) return 0;
    h->st.phase = LOBBY_CSS;
    return LOBBY_CHANGED;
}

int lobby_host_set_rules(lobby_host *h, const lobby_rules *r)
{
    if (!memcmp(r, &h->st.rules, sizeof(*r))) return 0;
    if (r->handicap != h->st.rules.handicap && r->handicap == 1) {
        /* each Human door's console sends its Auto handicap, if it is another; the others' are as they gave them */
        for (int i = 0; i < LOBBY_SLOTS; ++i)
            if (h->st.slot[i].kind == LOBBY_HUMAN) h->own_hc[i] = h->st.slot[i].handicap;
    }
    h->st.rules = *r;
    return LOBBY_CHANGED;
}

int lobby_host_set_in_use(lobby_host *h, int port, int doors)
{
    if (port < 0 || port >= LOBBY_SLOTS) return 0;
    h->in_use_by[port] = (uint8_t)(doors & 0xF);
    uint8_t all = 0;
    for (int i = 0; i < LOBBY_SLOTS; ++i) all |= h->in_use_by[i];
    if (all == h->st.in_use) return 0;
    h->st.in_use = all;
    return LOBBY_CHANGED;
}

int lobby_host_edit_door(lobby_host *h, int from, int slot, const lobby_slot *s, int base)
{
    if (slot < 0 || slot >= LOBBY_SLOTS || from < 0 || from >= LOBBY_SLOTS) return 0;
    const lobby_slot *cur = &h->st.slot[slot];
    uint8_t kind = s->kind > LOBBY_EMPTY ? LOBBY_EMPTY : s->kind;
    /* the sender did not switch the kind, but the door's kind is no longer the one it saw: an edit from an older view */
    if (base && kind == base - 1 && cur->kind != base - 1) return 0;
    /* in another console's hands (vanilla: a door whose slider, token or name tag list is in use cannot be toggled) */
    if (((h->st.in_use & ~h->in_use_by[from]) >> slot & 1) && kind != cur->kind) return 0;
    return h->st.phase != LOBBY_CSS ? 0 : set_door(h, slot, s, from == slot);
}

int lobby_host_set_busy(lobby_host *h, int port, int busy)
{
    if (port < 0 || port >= LOBBY_SLOTS) return 0;
    uint8_t bit = (uint8_t)(1u << port);
    uint8_t why = busy <= 0 ? 0 : busy > LOBBY_BUSY_MAX ? LOBBY_BUSY_SLIDER : (uint8_t)busy;
    uint8_t n = why ? (uint8_t)(h->st.busy | bit) : (uint8_t)(h->st.busy & ~bit);
    if (n == h->st.busy && why == h->st.busy_why[port]) return 0;
    h->st.busy = n;
    h->st.busy_why[port] = why;
    return LOBBY_CHANGED;
}

int lobby_host_command(lobby_host *h, int from, const uint8_t *cmd, int len)
{
    if (len < 1 || from < 0 || from >= LOBBY_SLOTS) return 0;
    /* Only a console this lobby has seen arrive (lobby_host_sync) may act. A command can still be queued from a
     * console that has since left, or that sits on a port whose arrival is not applied yet: acting on it would edit a
     * door on behalf of a console that is not there (a left console's door already turned into a CPU, say). */
    if (!(h->present & (1u << from))) return 0;
    switch (cmd[0]) {
        case LCMD_DOOR: {
            if (len < 17) return 0;
            int base = len >= 18 ? cmd[17] : 0;    /* an older sender has no base: as before */
            lobby_slot s;
            memset(&s, 0, sizeof(s));
            s.kind = cmd[2]; s.fighter = cmd[3]; s.color = cmd[4]; s.team = cmd[5]; s.level = cmd[6]; s.chosen = cmd[7];
            memcpy(s.tag, cmd + 8, LOBBY_TAG_BYTES);
            s.handicap = cmd[16];
            int slot = cmd[1];
            if (slot >= LOBBY_SLOTS) return 0;
            const lobby_slot *cur = &h->st.slot[slot];
            if (slot != from && (h->present & (1u << slot)) && cur->kind == LOBBY_HUMAN) {
                /* Another console's Human door: its fighter, costume, tag, hand and handicap are that console's own.
                 * Anyone may still flip it to CPU or closed, or change its team, as with a GameCube door. */
                s.fighter = cur->fighter; s.color = cur->color; s.chosen = cur->chosen;
                memcpy(s.tag, cur->tag, LOBBY_TAG_BYTES);
                s.handicap = cur->handicap;
            }
            return lobby_host_edit_door(h, from, slot, &s, base);
        }
        case LCMD_START: return lobby_host_start(h, from);
        case LCMD_STAGE:
            if (len < 4) return 0;
            return lobby_host_pick_stage(h, from, (cmd[1] << 8) | cmd[2], cmd[3]);
        case LCMD_BUSY:                            /* the sender's own bit only, and the doors it is using */
            if (len < 2) return 0;
            return lobby_host_set_busy(h, from, cmd[1]) | lobby_host_set_in_use(h, from, len >= 3 ? cmd[2] : 0);
        case LCMD_RESULTS:
            if (len < 3) return 0;
            return lobby_host_results(h, from, cmd[1], cmd[2]);
        case LCMD_UNLOCKS:                            /* in any phase; the running match keeps what it started with */
            if (len >= 2) h->unlocks_by[from] = cmd[1] & LOBBY_UNLOCKS;
            return 0;
        case LCMD_TAG: {
            if (len < 2 + LOBBY_TAG_BYTES) return 0;
            int first = !(h->own_known >> from & 1);
            memcpy(h->own_tag[from], cmd + 1, LOBBY_TAG_BYTES);
            h->own_hc[from] = cmd[1 + LOBBY_TAG_BYTES] <= 9 ? cmd[1 + LOBBY_TAG_BYTES] : 0;
            h->own_known |= 1u << from;
            /* another console opened the door before this came, and may have pressed Start too: it gets its tag now */
            if (!first || h->st.slot[from].kind != LOBBY_HUMAN) return 0;
            if (h->st.phase != LOBBY_CSS && (h->st.phase != LOBBY_STAGE || h->st.stage_picked)) return 0;
            lobby_slot s = h->st.slot[from];
            return set_door(h, from, &s, 0);
        }
        case LCMD_BACK: return lobby_host_back(h, from, len >= 2 && cmd[1] == 1);
        default: return 0;
    }
}

int lobby_host_unlocks(const lobby_host *h)
{
    int all = h->present ? LOBBY_UNLOCKS : 0;
    for (int i = 0; i < LOBBY_SLOTS; ++i)
        if (h->present >> i & 1) all &= h->unlocks_by[i];
    return all;
}

void lobby_host_match_began(lobby_host *h, int again)
{
    /* Joins and leaves still waiting (from the tied game before a sudden death) stay for lobby_host_match_over. */
    h->st.phase = LOBBY_MATCH;
    h->st.played = (uint8_t)((again ? h->st.played & h->present : h->present) & 0xF);
    h->st.ready = 0;
    h->st.advance = 0;
    h->left_played = 0;
    h->st.gone = 0;
    memset(h->st.gone_name, 0, sizeof(h->st.gone_name));
    memset(h->played_name, 0, sizeof(h->played_name));
    memset(&h->st.status, 0, sizeof(h->st.status));
}

void lobby_host_name(lobby_host *h, int port, const char *name)
{
    if (port < 0 || port >= LOBBY_SLOTS) return;
    memset(h->played_name[port], 0, LOBBY_NAME_BYTES);
    if (name) {
        size_t n = strnlen(name, LOBBY_NAME_BYTES - 1);
        while (n > 0 && ((unsigned char)name[n] & 0xC0) == 0x80) --n;   /* not inside a character */
        memcpy(h->played_name[port], name, n);
    }
}

int lobby_host_set_status(lobby_host *h, const lobby_status *st)
{
    if (h->st.phase != LOBBY_MATCH) return 0;
    lobby_status n = *st;
    n.valid = 1;
    if (!memcmp(&n, &h->st.status, sizeof(n))) return 0;
    h->st.status = n;
    return LOBBY_CHANGED;
}

int lobby_host_match_over(lobby_host *h)
{
    unsigned now = h->present;                    /* what the module last told us; a join or leave in the match is applied now */
    h->st.phase = LOBBY_CSS;
    h->st.stage_picked = 0;
    h->st.mode = 0;
    h->st.played = h->st.ready = h->st.advance = 0;
    h->left_played = 0;
    h->st.gone = 0;
    memset(h->st.gone_name, 0, sizeof(h->st.gone_name));
    memset(&h->st.status, 0, sizeof(h->st.status));
    unsigned joined = h->joined_in_match, left = h->left_in_match;
    h->joined_in_match = h->left_in_match = 0;
    int changed = LOBBY_CHANGED;
    for (int i = 0; i < LOBBY_SLOTS; ++i) {
        unsigned bit = 1u << i;
        if (left & bit) console_leaves(h, i);
        if (joined & bit) console_arrives(h, i);
    }
    h->present = now;
    return changed;
}

int lobby_host_results_begin(lobby_host *h)
{
    if (h->st.phase != LOBBY_MATCH) return 0;
    h->st.phase = LOBBY_RESULTS;
    /* a console that left during the match, even if another has taken its port since */
    h->st.ready = (uint8_t)(h->st.played & (~h->present | h->left_played) & 0xF);
    h->st.advance = 0;
    return LOBBY_CHANGED;
}

int lobby_host_results(lobby_host *h, int from, int ready, int advance)
{
    if (h->st.phase != LOBBY_RESULTS || from < 0 || from >= LOBBY_SLOTS || !(h->st.played & (1u << from))) return 0;
    if (h->left_played & (1u << from)) return 0;   /* the console on that port now did not play this match */
    uint8_t bit = (uint8_t)(1u << from);
    uint8_t r = ready ? (uint8_t)(h->st.ready | bit) : (uint8_t)(h->st.ready & ~bit);
    uint8_t a = advance > 2 ? 2 : advance > h->st.advance ? (uint8_t)advance : h->st.advance;
    if (r == h->st.ready && a == h->st.advance) return 0;
    h->st.ready = r;
    h->st.advance = a;
    return LOBBY_CHANGED;
}

int lobby_host_results_over(lobby_host *h, const uint8_t *stars, const uint8_t *handicap)
{
    if (h->st.phase != LOBBY_RESULTS && h->st.phase != LOBBY_MATCH) return 0;
    int changed = lobby_host_match_over(h);
    for (int i = 0; i < LOBBY_SLOTS; ++i) {
        if (stars) h->st.stars[i] = stars[i];
        lobby_slot *l = &h->st.slot[i];
        if (handicap && handicap[i] >= 1 && handicap[i] <= 9 && l->kind != LOBBY_EMPTY) {
            l->handicap = handicap[i];
            if (l->kind == LOBBY_HUMAN) h->own_hc[i] = handicap[i];
        }
    }
    return changed;
}

/* ---- the match block ---- */

static void put_u16(unsigned char *p, unsigned v) { p[0] = (unsigned char)(v >> 8); p[1] = (unsigned char)v; }

static void put_f32(unsigned char *p, float f)
{
    uint32_t v;
    memcpy(&v, &f, 4);
    p[0] = (unsigned char)(v >> 24); p[1] = (unsigned char)(v >> 16); p[2] = (unsigned char)(v >> 8); p[3] = (unsigned char)v;
}

/* Handicap 1..9 -> attack and defense ratios: vanilla's table (gm_1601.static.h lbl_803B7930), used by gm_80167BC8 when a
 * VS match starts with handicap on. Copied because the block is built natively, on the host. */
static const float handicap_ratio[9][2] = {
    { 0.35f, 2.857143f }, { 0.4f, 2.5f }, { 0.46f, 2.173913f }, { 0.53f, 1.8867925f }, { 0.61f, 1.6393442f },
    { 0.7f, 1.4285715f }, { 0.8f, 1.25f }, { 0.93f, 1.0752689f }, { 1.07f, 0.9345794f },
};

void lobby_build_block(unsigned char *b, const lobby_state *s, unsigned rng_offset, int delay)
{
    memcpy(b, block_template, 0x138);
    memset(b + 0x138, 0, LOBBY_BLOCK_SIZE - 0x138);
    const lobby_rules *r = &s->rules;
    int stocks = r->stocks >= 1 && r->stocks <= 99 ? r->stocks : 4;
    int minutes = r->minutes >= 1 && r->minutes <= 99 ? r->minutes : 8;
    int teams = r->teams ? 1 : 0;

    /* The doors. The nametag stays 0x78 (none) for every slot: the shared block carries no save-dependent id, a
     * console that has chosen a tag shows it for its own slot, and the others come from the lobby (engine side). */
    for (int i = 0; i < LOBBY_SLOTS; ++i) {
        const lobby_slot *l = &s->slot[i];
        unsigned char *p = b + 0x60 + 0x24 * i;
        int used = l->kind != LOBBY_EMPTY && l->chosen == 1;
        p[1] = !used ? 3 : l->kind == LOBBY_HUMAN ? 0 : 1;
        p[0xA] = 0x78;
        p[0xC] = used && l->kind == LOBBY_HUMAN ? 0xC0 : 0x40;
        p[5] = (unsigned char)i;                    /* spawn point */
        p[9] = 0;
        if (!used) continue;
        p[0] = l->fighter;
        p[2] = (unsigned char)stocks;
        p[3] = l->color;
        p[7] = 0;
        p[9] = teams ? l->team : 0;
        p[0xE] = 4;
        p[0xF] = l->kind == LOBBY_CPU ? l->level : 1;
        p[0x10] = p[0x11] = 0;
        /* Handicap (PlayerInitData +8, attack ratio +0x18, defense ratio +0x1C): with the host's handicap on, each
         * door's own value (auto: from the save of the console that owns the door; fixed: the door's slider). Off, the
         * template's (9, ratios 1.0), as vanilla leaves them. */
        if (r->handicap != 0 && l->handicap >= 1 && l->handicap <= 9) {
            p[8] = l->handicap;
            put_f32(p + 0x18, handicap_ratio[l->handicap - 1][0]);
            put_f32(p + 0x1C, handicap_ratio[l->handicap - 1][1]);
        }
    }
    /* Shades for the same character and costume (Sheik counts as Zelda). */
    unsigned keys[4], counts[4];
    int nkeys = 0;
    for (int i = 0; i < LOBBY_SLOTS; ++i) {
        unsigned char *p = b + 0x60 + 0x24 * i;
        if (p[1] == 3) continue;
        unsigned char ch = p[0];
        if (ch == 0x13) ch = 0x12;
        unsigned key = ((unsigned)ch << 8) | p[3];
        int k = 0;
        while (k < nkeys && keys[k] != key) ++k;
        if (k == nkeys) { keys[nkeys] = key; counts[nkeys] = 0; ++nkeys; }
        p[7] = (unsigned char)counts[k];
        counts[k] += 1;
    }

    /* Rules (StartMeleeRules, src/melee/mn/types.h; its bitfields are big-endian, the first field in the top bits).
     * byte 0: match_kind (bits 7-5), x0_3 (4-2), timer_enabled (1), timer_counts_up (0); byte 1: friendly_fire (0);
     * byte 2: is_stock (7), disable_pausing (3); byte 3: x3_0, the score display (7); 0x8 is_teams; 0xB item_freq;
     * 0xC sd_penalty; 0xE stkind; 0x10 time_limit (u32, seconds); 0x20 the item mask (u64); 0x30 the damage ratio. */
    b[0x8] = (unsigned char)teams;
    b[0xE] = (unsigned char)(s->stage >> 8);
    b[0xF] = (unsigned char)s->stage;
    if (r->melee_valid) {
        const uint8_t *m = r->melee;
        int kind = m[0] >> 5;
        b[0x0] = (unsigned char)((b[0x0] & 0x1C) | (m[0] & 0xE3));
        b[0x1] = (unsigned char)((b[0x1] & 0xFE) | (m[1] & 0x01));
        b[0x2] = (unsigned char)((b[0x2] & 0x77) | (m[2] & 0x08) | (kind == 1 ? 0x80 : 0));   /* is_stock: a stock match */
        b[0x3] = (unsigned char)((b[0x3] & 0x7F) | (m[3] & 0x80));
        b[0xB] = m[0xB];
        b[0xC] = m[0xC];
        memcpy(b + 0x10, m + 0x10, 4);
        memcpy(b + 0x20, m + 0x20, 8);
        memcpy(b + 0x30, m + 0x30, 4);
    } else {
        b[0x0] = r->time_mode ? 0x12 : 0x32;        /* a time or stock match, the timer on */
        b[2] &= 0xF7;                               /* pause allowed */
        if (r->time_mode) b[2] &= 0x7F;             /* timed match: not a stock match */
        b[0x1] = (unsigned char)((b[0x1] & 0xFE) | (!teams || r->friendly_fire));
        b[0x10] = 0; b[0x11] = 0;
        put_u16(b + 0x12, (unsigned)(minutes * 60));
        b[0xB] = r->items ? (unsigned char)(r->items - 1) : 0xFF;   /* item_freq: -1 = no items */
    }

    b[0x138] = (unsigned char)(rng_offset >> 24);
    b[0x139] = (unsigned char)(rng_offset >> 16);
    b[0x13A] = (unsigned char)(rng_offset >> 8);
    b[0x13B] = (unsigned char)rng_offset;
    b[0x13C] = 0;                                   /* the local index: the caller sets it per console */
    b[0x13D] = (unsigned char)(delay < 1 ? 1 : delay > 15 ? 15 : delay);
    b[0x13E] = s->alt_stage;
    b[0x13F] = 0;
}
