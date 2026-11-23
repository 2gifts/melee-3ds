/* Slippi online play, engine side: a lockstep peer.
 *
 * Slippi's online codes (Online/Core: TriggerSendInput, StartEngineLoop,
 * InitOnlinePlay) as native code, after Melee Unlocked's shim/mu_online.c
 * (GPL-3.0-or-later), minus prediction and rollback. A frame only runs once
 * the remote pad for it has arrived; until then the pad sample is skipped,
 * exactly as Slippi's games skip samples when one runs ahead. The PC peer
 * predicts and rolls back on its own, so it never notices the difference.
 *
 * Frame numbers: online pad frame N is consumed by the engine body whose
 * unpaused-frame counter (gm_80479D58.unk_8) is N at its start.
 *
 * Active when sdmc:/3ds/melee/slippi/config.ini names an opponent:
 *   opponent=ABCD#123   character=2  color=0  stage=32  stage_select=1  delay=4
 */
#include <stdio.h>
#include <string.h>
#include <melee/cm/camera.h>
#include <melee/ft/fighter.h>
#include <melee/ft/ftlib.h>
#include <melee/ft/types.h>
#include <melee/gm/gm_1A45.h>
#include <melee/gm/gmvs.h>
#include <melee/gm/gmvsmelee.h>
#include <melee/mn/mnname.h>
#include <melee/gm/types.h>
#include <melee/lb/lbaudio_ax.h>
#include <melee/mn/types.h>
#include <melee/pl/player.h>
#include <sysdolphin/baselib/cobj.h>
#include <sysdolphin/baselib/controller.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/gobjproc.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/random.h>
#include <slippi_engine.h>
#include <slippi_net_bridge.h>
#include <slippi_rules.h>
#include <slippi_seed.h>

void mp_platform_log(const char* text);
void mp_slippi_gmvs_end_online(int pauser);   /* gmvs.c (tools/slippi_edits/online.py) */
int mp_slippi_engine_leaving(void);          /* gm_1A45.c (tools/slippi_edits/online.py) */
extern StaticPlayer player_slots[];

#define CONFIG_PATH "sdmc:/3ds/melee/slippi/config.ini"

enum {
    PAD_SIZE = 12,
    MIN_DELAY = 1,
    MAX_DELAY = 15,
    UNFREEZE_FRAME = 84,
    START_SYNC_FRAME = UNFREEZE_FRAME - 6,
    DESYNC_ENTRIES = 21,
    RESP_NORMAL = 1,
    RESP_SKIP = 2,
    RESP_DISCONNECTED = 3,
    BLOCK_SIZE = 0x138,
    /* Catch-up allowance: 1.6 frames (LAN), up to 5 on a slow link (the PC
     * rolls back up to 7 frames, so it absorbs the 3DS running behind). */
    LAG_ALLOW_MIN_US = 16683 + 10000,
    LAG_ALLOW_MAX_US = 5 * 16683,
};

typedef struct {
    int frame;
    u32 checksum;
} DesyncLocal;

static struct {
    int configured;           /* 0 unknown, 1 online, -1 offline */
    char opponent[24];
    int character, color, stage, stage_select, delay_setting, record;
    int test_inputs, test_end_frame;   /* automated tests (config.ini) */
    int auto_match;           /* auto_match=1: boot straight into the match (tests) */
    int prefetched_remote;
    int started;              /* matchmaking started */
    int selections_sent;
    int pending;              /* match negotiated, waiting for its scene */
    u8 block[BLOCK_SIZE + 8];
    int active;
    u8 local_index, remote_index, delay;
    int nplayers;             /* local wireless: consoles in the match, 0 for online play */
    unsigned cpu_applied;     /* local wireless: slots already switched to a CPU */
    u32 rng_offset;
    MPSeedHistory seed;
    int frame;
    u8 last_local[PAD_SIZE];
    u8 delay_index;
    u8 delay_buffer[MAX_DELAY][PAD_SIZE];
    int finalized, stable_finalized;
    u32 tx_checksum;
    int desync_last_frame;
    u8 desync_write_idx;
    DesyncLocal desync_local[DESYNC_ENTRIES];
    int disconnected, disconnect_shown, desync_shown, game_over, game_end_frame;
    unsigned skips, skip_run, frames, waits, wait_ms, longest_wait_ms, no_sample_bodies;
    unsigned load_mark_ms, load_mark_opens, load_mark_open_ms, load_mark_bytes, load_logging;
    int advance_left, advance_gap, advancing, drop_samples, last_drop_frame;
    unsigned advances, dropped;
    int lag_allow_us;         /* how far behind the PC we may run before catching up */
    unsigned wait_mark, calm_windows;
} on;

static void logf_(const char* fmt, int a, int b, int c)
{
    char line[200];
    snprintf(line, sizeof line, fmt, a, b, c);
    mp_platform_log(line);
}

static u32 be32(const u8* p) { return (u32) p[0] << 24 | (u32) p[1] << 16 | (u32) p[2] << 8 | p[3]; }

static int global_frame(void)
{
    return (int) gm_801A4BB8();
}

/* ---- configuration ---- */

static int parse_int(const char* s, int fallback)
{
    int v = 0, sign = 1, any = 0;
    if (*s == '-') {
        sign = -1;
        s++;
    }
    while (*s >= '0' && *s <= '9') {
        v = v * 10 + (*s++ - '0');
        any = 1;
    }
    return any ? v * sign : fallback;
}

static void load_config(void)
{
    const char* text;
    unsigned size, i = 0;
    if (on.configured) {
        return;
    }
    on.configured = -1;
    on.prefetched_remote = -1;
    on.character = 2;   /* Fox */
    on.color = 0;
    on.stage = 32;      /* Final Destination */
    on.stage_select = 1;
    on.delay_setting = 4;
    text = mp_platform_slippi_file_load(CONFIG_PATH);
    if (text == NULL) {
        return;
    }
    size = mp_platform_slippi_file_size();
    while (i < size) {
        char line[96];
        unsigned n = 0;
        while (i < size && text[i] != '\n' && n + 1 < sizeof line) {
            if (text[i] != '\r') {
                line[n++] = text[i];
            }
            i++;
        }
        while (i < size && text[i] != '\n') {
            i++;
        }
        i++;
        line[n] = 0;
        if (line[0] == '#' || line[0] == ';') {
            continue;
        }
        if (strncmp(line, "opponent=", 9) == 0) {
            strncpy(on.opponent, line + 9, sizeof on.opponent - 1);
        } else if (strncmp(line, "character=", 10) == 0) {
            on.character = parse_int(line + 10, on.character);
        } else if (strncmp(line, "color=", 6) == 0) {
            on.color = parse_int(line + 6, on.color);
        } else if (strncmp(line, "stage=", 6) == 0) {
            on.stage = parse_int(line + 6, on.stage);
        } else if (strncmp(line, "stage_select=", 13) == 0) {
            on.stage_select = parse_int(line + 13, on.stage_select);
        } else if (strncmp(line, "test_inputs=", 12) == 0) {
            on.test_inputs = parse_int(line + 12, 0);
        } else if (strncmp(line, "test_end_frame=", 15) == 0) {
            on.test_end_frame = parse_int(line + 15, 0);
        } else if (strncmp(line, "auto_match=", 11) == 0) {
            on.auto_match = parse_int(line + 11, 0);
        } else if (strncmp(line, "record=", 7) == 0) {
            on.record = parse_int(line + 7, 0);
        } else if (strncmp(line, "delay=", 6) == 0) {
            on.delay_setting = parse_int(line + 6, on.delay_setting);
        }
    }
    mp_platform_free((void*) text);
    if (mp_platform_slippi_session() == 2) {
        return;   /* the boot menu chose offline */
    }
    if (on.opponent[0] != 0) {
        on.configured = 1;
        mp_platform_slippi_unlimited();
        logf_("Slippi online: configured (character %d, stage %d, delay %d)\n", on.character, on.stage,
              on.delay_setting);
    }
}

int mp_slippi_online_configured(void)
{
    load_config();
    return on.configured > 0;
}

/* ---- pads ---- */

static void pad_to_wire(u8* out, const PADStatus* pad)
{
    out[0] = (u8) (pad->button >> 8);
    out[1] = (u8) pad->button;
    out[2] = (u8) pad->stickX;
    out[3] = (u8) pad->stickY;
    out[4] = (u8) pad->substickX;
    out[5] = (u8) pad->substickY;
    out[6] = pad->triggerLeft;
    out[7] = pad->triggerRight;
    out[8] = pad->analogA;
    out[9] = pad->analogB;
    out[10] = (u8) pad->err;
    out[11] = 0;
}

static void wire_to_pad(PADStatus* pad, const u8* in)
{
    pad->button = (u16) (in[0] << 8 | in[1]);
    pad->stickX = (s8) in[2];
    pad->stickY = (s8) in[3];
    pad->substickX = (s8) in[4];
    pad->substickY = (s8) in[5];
    pad->triggerLeft = in[6];
    pad->triggerRight = in[7];
    pad->analogA = in[8];
    pad->analogB = in[9];
    pad->err = (s8) in[10];
}

static void clamp_stick_at_rest(PADStatus* pad)
{
    if (pad->stickX >= -2 && pad->stickX <= 2 && pad->stickY >= -2 && pad->stickY <= 2) {
        pad->stickX = pad->stickY = 0;
    }
    if (pad->substickX >= -2 && pad->substickX <= 2 && pad->substickY >= -2 && pad->substickY <= 2) {
        pad->substickX = pad->substickY = 0;
    }
}

/* ---- the desync checksum (StartEngineLoop FN_COMPUTE_CHECKSUM) ---- */

static u32 float_bits(float f)
{
    u32 v;
    memcpy(&v, &f, 4);
    return v;
}

static u32 compute_checksum(void)
{
    u32 acc = 0;
    float sum = 0.0F;
    int i, k;
    for (i = 0; i < 4; i++) {
        for (k = 0; k < 2; k++) {
            HSD_GObj* gobj = player_slots[i].player_entity[k];
            Fighter* fp;
            if (gobj == NULL) {
                continue;
            }
            fp = gobj->user_data;
            acc ^= (u32) fp->motion_id;
            acc ^= float_bits(fp->cur_pos.x);
            acc ^= float_bits(fp->cur_pos.y);
            acc ^= float_bits(fp->dmg.x1830_percent);
            acc ^= (u32) fp->x8_spawnNum;
            sum = sum + fp->cur_pos.x;
            sum = sum + fp->cur_pos.y;
            sum = sum + fp->dmg.x1830_percent;
        }
        acc ^= (u8) player_slots[i].stocks;
    }
    return (((acc >> 16) ^ (acc & 0xFFFF)) << 16) | ((u32) (s32) sum & 0xFFFF);
}

/* Match-load timing: each mark logs the time, SD opens and bytes since the
 * previous one (the "match ready" mark starts the series). */
static void load_mark(const char* what, int start)
{
    unsigned ms = mp_platform_slippi_ms(), opens = mp_platform_slippi_sd_stat(0),
             open_ms = mp_platform_slippi_sd_stat(1), bytes = mp_platform_slippi_sd_stat(2);
    char line[200];
    if (!start) {
        snprintf(line, sizeof line,
                 "Slippi load: %s after %u ms (SD opens %u taking %u ms, %u KB read; %u reads from RAM so far)\n",
                 what, ms - on.load_mark_ms, opens - on.load_mark_opens, open_ms - on.load_mark_open_ms,
                 (bytes - on.load_mark_bytes) / 1024, mp_platform_slippi_prefetch_hits());
        mp_platform_log(line);
    }
    on.load_mark_ms = ms;
    on.load_mark_opens = opens;
    on.load_mark_open_ms = open_ms;
    on.load_mark_bytes = bytes;
}

/* The VS splash's marks (online_mode.c). */
void mp_slippi_load_mark(const char* what)
{
    load_mark(what, 0);
}

static int hooks_on(void)
{
    return on.active && mp_slippi_engine_leaving() == 0;
}

/* ---- the pads of each engine body ----
 * Slippi assigns online frame N to the pad sample that the engine body whose
 * unpaused-frame counter (gm_80479D58.unk_8) is N consumes (Melee Unlocked
 * measured this on the console code). The 3DS loads matches more slowly, so
 * its pad alarm keeps firing during the match's on_enter; numbering samples at
 * PADRead time would hand online frames to samples the scene loop then
 * flushes, shifting every remote input. So the exchange happens here, at the
 * top of the body, on the queue entry the body is about to read, and the body
 * waits until the remote pad for its frame has arrived. */

/* Right after PADRead: nonzero drops the sample, so the engine runs one
 * frame fewer this period. Used by the time sync (mp_slippi_online_frame_end)
 * when this 3DS runs ahead of the opponent: its pad timer is exactly 60 Hz,
 * Dolphin's frames are 59.94 Hz, and a peer that drifts ahead makes the PC
 * believe it is behind (rollbacks, speed-ups and Dolphin's "poor match
 * performance" banner). Dolphin drops samples the same way (skip frames). */
int mp_slippi_online_pad_renew(PADStatus* stat)
{
    (void) stat;
    if (!hooks_on() || on.drop_samples <= 0) {
        return 0;
    }
    on.drop_samples--;
    on.dropped++;
    return 1;
}

void mp_platform_idle(void);

/* Automated tests (test_inputs=SEED): a deterministic pad per frame in place
 * of the 3DS controls, held a few frames like a person would, never Start;
 * test_end_frame=N pauses at N and ends the match with L+R+A+Start. */
static void test_pad(PADStatus* pad, int frame)
{
    u32 x = (u32) (frame / 6) * 2654435761u ^ (u32) on.test_inputs * 40503u;
    static const u16 buttons[] = {0, 0, 0, 0x0100, 0x0200, 0x0400, 0x0040, 0x0100, 0x0020, 0};
    x ^= x >> 15;
    x *= 2246822519u;
    x ^= x >> 13;
    memset(pad, 0, sizeof *pad);
    pad->stickX = (s8) ((int) ((x >> 3) % 161) - 80);
    pad->stickY = (s8) ((int) ((x >> 11) % 161) - 80);
    if ((x >> 20) % 5 == 0) {
        pad->substickX = (s8) ((int) ((x >> 23) % 161) - 80);
    }
    pad->button = buttons[(x >> 27) % 10];
    if (pad->button & 0x0040) {
        pad->triggerLeft = 140;
    }
    if (on.test_end_frame > 0 && frame >= on.test_end_frame) {
        memset(pad, 0, sizeof *pad);
        if (frame < on.test_end_frame + 3) {
            pad->button = 0x1000;                        /* Start: pause */
        } else if (frame > on.test_end_frame + 20) {
            pad->button = 0x1000 | 0x0040 | 0x0020 | 0x0100;   /* L+R+A+Start */
            pad->triggerLeft = pad->triggerRight = 200;
        }
    }
}

/* Section 11 of TriggerSendInput: the random bits leave the pads (they sit
 * where analogA is) before the game sees them, and go into the frame's seed. */
static void take_seed_bits(PADStatus* stat, int frame)
{
    MPSeedPad pads[MP_SEED_PORTS];
    int i;
    for (i = 0; i < MP_SEED_PORTS; i++) {
        int playing = i == on.local_index || i == on.remote_index;
        pads[i].buttons = playing ? stat[i].button : 0;
        pads[i].stick_x = stat[i].stickX;
        pads[i].stick_y = stat[i].stickY;
        pads[i].rng_bits = playing ? stat[i].analogA : 0;
        pads[i].character = playing ? (int) Player_GetPlayerCharacter(i) : -1;
        stat[i].analogA = 0;
    }
    mp_seed_frame(&on.seed, frame, pads);
}

/* A dropped console's fighter becomes a level 3 CPU (the host decides, in the bundle, so every console does
 * this at the same frame). */
static void take_over_slot(int slot)
{
    Player_SetSlottype(slot, Gm_PKind_Cpu);
    Player_SetPlayerAndEntityCpuType(slot, 4);
    Player_SetPlayerAndEntityCpuLevel(slot, 3);
}

static int end_pauser(void)
{
    return on.nplayers > 0 ? 0 : on.remote_index;   /* local wireless: a lost link is the host's */
}

static void exchange_pads(int frame)
{
    PadLibData* p = &HSD_PadLibData;
    PADStatus* stat;
    PADStatus* source;
    u8 remote[64];
    int i, result, waited = 0;

    if (p->qcount == 0 || p->queue == NULL) {
        if (on.no_sample_bodies++ < 8) {
            logf_("Slippi online: body %d has no pad sample\n", frame, 0, 0);
        }
        mp_seed_skip_frame(&on.seed, frame);
        return;
    }
    stat = p->queue[p->qread].stat;
    if (frame < 1) {
        memset(stat, 0, 4 * sizeof *stat);
        mp_seed_skip_frame(&on.seed, frame);
        return;
    }
    if (frame < START_SYNC_FRAME - on.delay) {
        memset(stat, 0, 4 * sizeof *stat);
    }
    source = &stat[0];   /* the 3DS controls are port 1's pad */
    if (on.test_inputs && frame >= START_SYNC_FRAME - on.delay) {
        test_pad(source, frame);
    }
    clamp_stick_at_rest(source);
    if (source->err == -3) {
        wire_to_pad(source, on.last_local);
    }
    pad_to_wire(on.last_local, source);
    /* The opponent only ever sees the first 8 bytes; simulate ours the same
     * way. The ninth carries this pad's random bits (take_seed_bits). */
    memset(on.last_local + 8, 0, PAD_SIZE - 8);
    if (on.nplayers == 0) {
        on.last_local[MP_PAD_RNG_BITS] = (u8) mp_platform_slippi_net_random_byte();
    }

    for (i = 0; i < DESYNC_ENTRIES; i++) {
        if (on.desync_local[i].frame == on.stable_finalized) {
            on.tx_checksum = on.desync_local[i].checksum;
            break;
        }
    }
    for (;;) {
        mp_platform_slippi_net_poll();
        result = mp_platform_slippi_net_send_inputs(frame, on.delay, on.stable_finalized, on.tx_checksum,
                                                    on.last_local, remote);
        if (result != RESP_SKIP || on.game_over) {
            break;
        }
        if (waited++ == 0) {
            on.waits++;
        }
        if ((waited & 15) == 0) {
            mp_platform_slippi_wait_poll();
        }
        mp_platform_idle();   /* about 1 ms */
    }
    on.wait_ms += (unsigned) waited;
    if ((unsigned) waited > on.longest_wait_ms) {
        on.longest_wait_ms = (unsigned) waited;
    }
    if (result != RESP_NORMAL) {
        if (!on.disconnected) {
            logf_("Slippi online: disconnected at frame %d (%d)\n", frame, result, 0);
        }
        on.disconnected = 1;
        memset(remote, 0, sizeof remote);
    }
    if (on.nplayers > 0) {
        /* No random bits between consoles that trust each other: the frame's seed comes from the match's alone. */
        mp_seed_skip_frame(&on.seed, frame);
        /* Local wireless: the host's bundle holds every slot's pad for this frame, ours
         * included (the pad we sent `delay` frames ago). */
        unsigned mask = remote[48];
        for (i = 0; i < 4; i++) {
            if (i < on.nplayers) {
                wire_to_pad(&stat[i], remote + 12 * i);
            } else {
                memset(&stat[i], 0, sizeof stat[i]);
            }
        }
        if (result == RESP_NORMAL && (mask & (1u << on.local_index))) {
            /* The host has given up on us (it is waiting no more): leave the match. */
            logf_("Slippi online: the host made this console a CPU at frame %d\n", frame, 0, 0);
            on.disconnected = 1;
        }
        for (i = 0; i < on.nplayers; i++) {
            if (i != on.local_index && (mask & (1u << i)) && !(on.cpu_applied & (1u << i))) {
                on.cpu_applied |= 1u << i;
                if (on.block[0x61 + 0x24 * i] != 0) {
                    continue;   /* a CPU or empty door from the start: nothing to take over (only a Human fighter is) */
                }
                take_over_slot(i);
                logf_("Slippi online: player %d dropped; a level 3 CPU plays from frame %d\n", i + 1, frame, 0);
            }
        }
    } else {
        /* The local player's pad is the one from `delay` frames ago. */
        wire_to_pad(&stat[on.local_index], on.delay_buffer[on.delay_index]);
        memcpy(on.delay_buffer[on.delay_index], on.last_local, PAD_SIZE);
        on.delay_index = (u8) ((on.delay_index + 1) % on.delay);
        wire_to_pad(&stat[on.remote_index], remote);
        take_seed_bits(stat, frame);
    }
    {
        u8 w[4][PAD_SIZE];
        for (i = 0; i < 4; i++) {
            pad_to_wire(w[i], &stat[i]);
        }
        mp_slippi_record_online_inputs(w[0], w[1], on.tx_checksum);
        if (on.nplayers > 2) {
            mp_slippi_record_online_inputs_ports23(w[2], w[3]);
        }
    }
    on.finalized = frame;
    on.frames++;
    if (frame % 600 == 0) {
        logf_("Slippi online: frame %d, waited for the opponent %d times (%d ms)\n", frame, (int) on.waits,
              (int) on.wait_ms);
        logf_("Slippi online: ping %d ms, longest wait %d ms\n", mp_platform_slippi_net_ping_ms(),
              (int) on.longest_wait_ms, 0);
    }
}

/* ---- StartEngineLoop (801A4DE4), top of each engine body ---- */
void mp_slippi_online_frame_begin(void)
{
    int frame, offset, idx;

    if (!hooks_on()) {
        return;
    }
    frame = global_frame();
    if (on.load_logging && frame == 0) {
        load_mark("first frame (match set up)", 0);
    }
    if (on.load_logging && frame == 120) {
        load_mark("frame 120", 0);
        mp_platform_slippi_load_log(0);
        on.load_logging = 0;
    }
    mp_slippi_record_online_frame(frame);
    exchange_pads(frame);
    if (on.disconnected && !on.disconnect_shown && !on.game_over) {
        on.disconnect_shown = 1;
        mp_slippi_hud_message(1);
        mp_slippi_gmvs_end_online(end_pauser());
    }
    {
        int v = frame > on.finalized ? on.finalized : frame;
        if (v > on.stable_finalized) {
            on.stable_finalized = v;
        }
    }
    offset = frame - (on.desync_last_frame + 1);
    idx = on.desync_write_idx;
    if (offset >= 0) {
        on.desync_write_idx = (u8) ((on.desync_write_idx + 1) % DESYNC_ENTRIES);
        on.desync_last_frame = frame;
    }
    idx = (idx + offset) % DESYNC_ENTRIES;
    if (idx < 0) {
        idx += DESYNC_ENTRIES;
    }
    on.desync_local[idx].frame = frame;
    on.desync_local[idx].checksum = compute_checksum();

    if (frame != 0 && !on.desync_shown) {
        u8 remote_be[4];
        int cf = mp_platform_slippi_net_remote_checksum(remote_be);
        u32 remote = be32(remote_be);
        int k;
        if (cf > UNFREEZE_FRAME && cf <= on.stable_finalized) {
            for (k = 0; k < DESYNC_ENTRIES; k++) {
                u32 local;
                int diff;
                if (on.desync_local[k].frame != cf) {
                    continue;
                }
                local = on.desync_local[k].checksum;
                diff = (int) (s16) (local & 0xFFFF) - (int) (s16) (remote & 0xFFFF);
                if (diff < -1 || diff > 1 || (local >> 16) != (remote >> 16)) {
                    on.desync_shown = 1;
                    logf_("Slippi online: DESYNC at frame %d (ours %08X, theirs %08X)\n", cf, (int) local,
                          (int) remote);
                    /* StartEngineLoop: "DESYNC DETECTED", error sound, the
                     * game ends (no contest) like a disconnect. */
                    mp_slippi_hud_message(2);
                    lbAudioAx_80024030(3);
                    if (!on.game_over) {
                        mp_slippi_gmvs_end_online(end_pauser());
                    }
                }
                break;
            }
        }
    }
    if (!on.game_over) {
        if (gmVs_GetController_0()->match_result == 0) {
            on.game_end_frame = 0;
        } else {
            if (on.game_end_frame == 0) {
                on.game_end_frame = frame;
            }
            if (frame - on.game_end_frame > 7) {
                on.game_over = 1;
                logf_("Slippi online: match over at frame %d\n", frame, 0, 0);
            }
        }
    }
}

/* ---- end of each engine body: catching up (Dolphin's shouldAdvanceOnlineFrame) ----
 * A lockstep peer never runs ahead, but it can fall behind: the PC loads a
 * match faster and keeps its frames up to 7 ahead of our inputs. Every 30
 * frames, when the opponent is more than 26.7 ms ahead, queue an extra pad
 * sample on some of the next frames, so the scene loop runs an extra engine
 * body (the draw just skips a frame): up to 3 extra frames, one every 5. */
void lb_8001955C(void);
void fn_800195FC(void);

void mp_slippi_online_frame_end(void)
{
    int frame;
    if (!hooks_on() || on.game_over || on.disconnected) {
        return;
    }
    frame = global_frame();
    /* Running ahead: Dolphin halts up to 5 frames when more than 10 ms ahead
     * on the first 120 frames, then only slows its clock, by up to 0.5 % when
     * more than 8 ms ahead. The 3DS drops pad samples instead: whole frames
     * early on, then at most one frame per 180 (about 0.55 %). The offset is
     * noisy (both 3DS peers of a test pair read about +12 ms), so later drops
     * stay rare. */
    if (frame % 30 == 0 && on.drop_samples == 0 && !on.advancing) {
        int offset = mp_platform_slippi_net_time_offset_us();
        int n = 0;
        if (frame <= 120 && offset > 10000) {
            n = (offset - 10000) / 16683 + 1;
            n = n > 5 ? 5 : n;
        } else if (frame > 120 && offset > 8000 && frame - on.last_drop_frame >= 180) {
            n = 1;
        }
        if (n > 0) {
            on.drop_samples = n;
            on.last_drop_frame = frame;
            if (on.dropped < 20 || frame % 600 == 0) {
                logf_("Slippi online: %d us ahead at frame %d; dropping %d frames\n", offset, frame, n);
            }
        }
    }
    /* A peer that never rolls back needs the PC's pad for a frame when it
     * plays that frame. On a slow link (high or jittery ping) it arrives
     * after the PC's input delay has run out, so running level with the PC
     * means waiting for nearly every frame. Running a little behind it costs
     * the PC some rollback and the 3DS nothing: when the 3DS keeps waiting,
     * let it fall further behind before catching up (half a frame per busy
     * half second, up to 5 frames); give it back slowly once waits stop. */
    if (frame > 120 && frame % 30 == 0) {
        unsigned waits = on.waits - on.wait_mark;
        int before = on.lag_allow_us;
        on.wait_mark = on.waits;
        if (waits >= 4) {
            on.lag_allow_us += 16683 / 2;
            on.calm_windows = 0;
        } else if (waits == 0 && ++on.calm_windows >= 10) {
            on.lag_allow_us -= 16683 / 4;
            on.calm_windows = 0;
        }
        if (on.lag_allow_us > LAG_ALLOW_MAX_US) {
            on.lag_allow_us = LAG_ALLOW_MAX_US;
        }
        if (on.lag_allow_us < LAG_ALLOW_MIN_US) {
            on.lag_allow_us = LAG_ALLOW_MIN_US;
        }
        if (on.lag_allow_us != before && (on.lag_allow_us == LAG_ALLOW_MAX_US || on.lag_allow_us == LAG_ALLOW_MIN_US ||
                                          frame % 600 == 0)) {
            logf_("Slippi online: frame %d, may run up to %d us behind the opponent (%d waits)\n", frame,
                  on.lag_allow_us, (int) waits);
        }
    }
    /* As Dolphin: no advancing before frame 120; the PC's own start-up
     * stalls line the two games up first. */
    if (frame > 120 && frame % 30 == 0 && !on.advancing && on.drop_samples == 0) {
        int offset = mp_platform_slippi_net_time_offset_us();
        if (offset < -on.lag_allow_us) {
            int n = (-offset - on.lag_allow_us) / 16683 + 1;
            on.advance_left = n > 3 ? 3 : n;
            on.advance_gap = 0;
            on.advancing = on.advance_left > 0;
            if (on.advances < 20 || frame % 600 == 0) {
                logf_("Slippi online: %d us behind at frame %d; catching up %d frames\n", -offset, frame,
                      on.advance_left);
            }
        }
    }
    if (on.advancing) {
        if (on.advance_gap-- <= 0) {
            fn_800195FC();   /* one more pad sample: one more engine body */
            on.advances++;
            on.advance_gap = 4;
            if (--on.advance_left <= 0) {
                on.advancing = 0;
            }
        }
    }
}

/* ---- what the render pass does that gameplay reads ----
 * The PC draws every frame; a 3DS tick that is not followed by a draw still
 * needs the camera matrices (offscreen checks) and the fighters' bone
 * matrices (read raw by gameplay), as Slippi's rollback re-simulation runs
 * ExecCameraTasks between frames. */
void mp_slippi_tick_without_draw(void)
{
    HSD_GObj* gobj;
    if (!hooks_on() && !mp_slippi_replay_on()) {
        return;
    }
    if (Camera_80030A50() == NULL) {
        return;
    }
    Camera_8002A4AC(Camera_80030A50());
    HSD_CObjSetCurrent(Camera_80030A50()->hsd_obj);
    for (gobj = HSD_GObjPLinkHead[HSD_GOBJ_PLINK_FIGHTER]; gobj != NULL; gobj = gobj->next) {
        Fighter* fp = gobj->user_data;
        if (!fp->x221F_b3 && ftLib_80086A8C(gobj) && fp->parts != NULL && fp->kind < 33) {
            u32 n = ftPartsTable[fp->kind]->parts_num, i;
            for (i = 0; i < n; i++) {
                HSD_JObj* j = fp->parts[i].joint;
                if (j != NULL) {
                    HSD_JObjSetupMatrix(j);
                }
            }
        }
    }
}

/* ---- matchmaking, before the match scene (the online CSS's job) ---- */

void mp_slippi_online_boot_mode(u8* mode)
{
    if (mp_slippi_online_configured() && on.auto_match && !mp_slippi_replay_on()) {
        *mode = GM_DEBUG_VS;
    }
}

/* Blocks in the debug VS preload until both games agreed on the match. */
int mp_slippi_online_wait_match(void)
{
    int last_status = -1, polls = 0;
    if (!mp_slippi_online_configured() || mp_slippi_replay_on()) {
        return 0;
    }
    if (!on.started) {
        on.started = 1;
        logf_("Slippi online: looking for the opponent\n", 0, 0, 0);
        if (mp_platform_slippi_net_start(on.opponent) < 0) {
            mp_platform_log("Slippi online: could not start: ");
            mp_platform_log(mp_platform_slippi_net_error());
            mp_platform_log("\n");
            on.configured = -1;
            return 0;
        }
    } else {
        /* The next game. No reset here: the network layer already reset at
         * the last game's frame 1 (Dolphin's StartSlippiGame), and the
         * opponent's selections for this game may have arrived during the
         * results screen; clearing them would wait forever. */
        on.selections_sent = 0;
    }
    for (;;) {
        int status;
        mp_platform_slippi_net_poll();
        /* Sleep every pass (the network thread services the connection), so
         * the background file reader gets the CPU while we wait. */
        if ((polls & 15) == 0) {
            mp_platform_slippi_wait_poll();
        }
        mp_platform_idle();
        status = mp_platform_slippi_net_status();
        if (status != last_status) {
            last_status = status;
            logf_("Slippi online: status %d\n", status, 0, 0);
            if (status == 4 || status == 5) {
                /* Lost the opponent (or matchmaking failed): look again
                 * rather than falling through to the debug VS match. */
                mp_platform_log("Slippi online: ");
                mp_platform_log(mp_platform_slippi_net_error());
                mp_platform_log("; searching again\n");
                mp_platform_slippi_net_stop();
                for (int i = 0; i < 2000; i++) {
                    mp_platform_idle();
                }
                on.selections_sent = 0;
                if (mp_platform_slippi_net_start(on.opponent) < 0) {
                    mp_platform_log("Slippi online: could not restart: ");
                    mp_platform_log(mp_platform_slippi_net_error());
                    mp_platform_log("\n");
                }
                last_status = -1;
                continue;
            }
        }
        if (status == 3 && !on.selections_sent) {
            on.selections_sent = 1;
            /* Local wireless: a different fighter per console, so four are not identical. */
            mp_platform_slippi_net_set_selections(mp_platform_slippi_net_local_players() > 0
                                                      ? (on.character + mp_platform_slippi_net_local_index()) % 26
                                                      : on.character,
                                                  on.color, on.stage, on.stage_select);
            logf_("Slippi online: connected as player %d, ping %d ms; selections sent\n",
                  mp_platform_slippi_net_local_index() + 1, mp_platform_slippi_net_ping_ms(), 0);
        }
        if (status == 3 && mp_platform_slippi_net_match_block(on.block)) {
            on.pending = 1;
            logf_("Slippi load: %d files (%d KB) in the RAM cache\n", (int) mp_platform_slippi_prefetch_stat(0),
                  (int) mp_platform_slippi_prefetch_stat(1), 0);
            load_mark("match ready", 1);
            mp_platform_slippi_stage_extras((on.block[0xE] << 8) | on.block[0xF]);
            mp_platform_slippi_load_log(1);
            on.load_logging = 1;
            logf_("Slippi online: match ready, stage %d\n", (on.block[0xE] << 8) | on.block[0xF], 0, 0);
            return 1;
        }
        if (++polls % 10000 == 0) {
            logf_("Slippi online: still waiting (status %d)\n", status, 0, 0);
        }
    }
}

const unsigned char* mp_slippi_online_pending_block(void)
{
    return on.pending ? on.block : NULL;
}

/* The menu flow (online_mode.c): both players locked in on the CSS. */
int mp_slippi_online_take_match(void)
{
    if (mp_platform_slippi_net_status() != 3 || !mp_platform_slippi_net_match_block(on.block)) {
        return 0;
    }
    load_config();
    on.pending = 1;
    logf_("Slippi load: %d files (%d KB) in the RAM cache\n", (int) mp_platform_slippi_prefetch_stat(0),
          (int) mp_platform_slippi_prefetch_stat(1), 0);
    load_mark("match ready", 1);
    mp_platform_slippi_ahead_stop();
    mp_platform_slippi_load_log(1);
    on.load_logging = 1;
    logf_("Slippi online: match ready, stage %d\n", (on.block[0xE] << 8) | on.block[0xF], 0, 0);
    return 1;
}

int mp_slippi_online_local_index(void)
{
    return on.local_index;
}

int mp_slippi_online_delay(void)
{
    return on.delay;
}

/* ---- a group's name tags ----
 * Every remote slot of the match block keeps tag id 0x78 (none), so nothing here touches this console's save. A remote
 * player's tag is its 8 bytes of text from the lobby; ifnametag.c asks these two to draw it as vanilla does. */
static char group_tags[4][12];
static u8 group_tag_have[4];
static int group_tag_active;

int mp_slippi_tag_off(int slot)
{
    if (Player_GetNametagSlotID(slot) != 0x78) {
        return 0;
    }
    return !(group_tag_active && group_tag_have[slot & 3]);
}

char* mp_slippi_tag_text(int slot)
{
    if (Player_GetNametagSlotID(slot) == 0x78 && group_tag_active && group_tag_have[slot & 3]) {
        return group_tags[slot & 3];
    }
    return GetNameText(Player_GetNametagSlotID(slot));
}

static void group_tags_begin(StartMeleeData* data)
{
    unsigned char lobby[88];
    int i, j;
    group_tag_active = 0;
    memset(group_tag_have, 0, sizeof group_tag_have);
    if (on.nplayers <= 0 || !mp_platform_slippi_lobby_get(lobby)) {
        return;
    }
    /* this console's own tag keeps its real id (the shared block carries none) */
    data->players[on.local_index].nametag = gmVsMelee_GetVsData()->start.players[on.local_index].nametag;
    for (i = 0; i < 4; i++) {
        const unsigned char* door = lobby + 24 + 16 * i;
        if (i == on.local_index || door[0] != 0 || door[6] == 0) {
            continue;   /* only a Human door shows a tag */
        }
        for (j = 0; j < 8; j++) {
            group_tags[i][j] = door[6 + j] == '%' ? '?' : (char) door[6 + j];
        }
        group_tags[i][8] = 0;
        group_tag_have[i] = 1;
        group_tag_active = 1;
    }
}

/* ---- InitOnlinePlay (8016E748) ---- */

static void sync_rng_proc(HSD_GObj* gobj)
{
    (void) gobj;
    *seed_ptr = mp_seed_value(&on.seed, global_frame(), on.rng_offset);
}

void mp_slippi_online_start_melee(StartMeleeData* data)
{
    HSD_GObj* gobj;
    int i, delay;
    if (!on.pending) {
        return;
    }
    on.pending = 0;
    memcpy(data, on.block, BLOCK_SIZE);
    memset((u8*) data + 0x38, 0, 0x5C - 0x38);
    on.rng_offset = be32(on.block + BLOCK_SIZE);
    on.local_index = on.block[BLOCK_SIZE + 4] & 3;
    on.remote_index = on.local_index == 0 ? 1 : 0;
    on.nplayers = mp_platform_slippi_net_local_players();
    on.cpu_applied = 0;
    /* Online-only gameplay codes (LGL, GAME! hold) and the frozen Stadium choice; local wireless is mode 5 (no LGL). */
    mp_slippi_rules_set_online(on.nplayers > 0 ? 5 : 2 /* DIRECT */, on.local_index);
    mp_slippi_rules_set_frozen_stadium(on.block[BLOCK_SIZE + 6]);
    delay = on.block[BLOCK_SIZE + 5];
    if (delay < MIN_DELAY) {
        delay = on.delay_setting;
    }
    if (delay < MIN_DELAY) {
        delay = MIN_DELAY;
    }
    if (delay > MAX_DELAY) {
        delay = MAX_DELAY;
    }
    on.delay = (u8) delay;
    group_tags_begin(data);
    on.frame = 1;
    on.delay_index = 0;
    memset(on.delay_buffer, 0, sizeof on.delay_buffer);
    memset(on.last_local, 0, sizeof on.last_local);
    mp_seed_reset(&on.seed);
    memset(on.desync_local, 0, sizeof on.desync_local);
    on.finalized = on.stable_finalized = 0;
    on.tx_checksum = 0;
    on.desync_last_frame = 0;
    on.desync_write_idx = 0;
    on.disconnected = on.disconnect_shown = on.desync_shown = on.game_over = on.game_end_frame = 0;
    on.skips = on.skip_run = on.frames = on.waits = on.wait_ms = on.longest_wait_ms = on.no_sample_bodies = 0;
    on.advance_left = on.advance_gap = on.advancing = on.drop_samples = on.last_drop_frame = 0;
    on.advances = on.dropped = 0;
    on.lag_allow_us = LAG_ALLOW_MIN_US;
    on.wait_mark = 0;
    on.calm_windows = 0;
    *seed_ptr = on.rng_offset;
    /* No transformation from a held A. */
    for (i = 0; i < 4; i++) {
        HSD_PadCopyStatus[i].button = 0;
    }
    gobj = GObj_Create(4, 7, 0);
    HSD_GObj_SetupProc(gobj, sync_rng_proc, 0);
    on.active = 1;
    load_mark("scene preload done, match setup starting", 0);
    if (on.record) {
        mp_slippi_record_online_begin();
    }
    logf_("Slippi online: match starts, local port %d, delay %d, rng offset %08X\n", on.local_index + 1,
          on.delay, (int) on.rng_offset);
}

void mp_slippi_online_match_exit(void)
{
    if (!on.active) {
        return;
    }
    mp_slippi_record_online_end();
    mp_slippi_rules_set_online(-1, 0);
    mp_slippi_rules_set_frozen_stadium(0);   /* offline Stadium transforms again */
    logf_("Slippi online: match exit after %d frames, %d waits for the opponent, desync %d\n", (int) on.frames,
          (int) on.waits, on.desync_shown);
    logf_("Slippi online: waited %d ms in total, longest %d ms\n", (int) on.wait_ms, (int) on.longest_wait_ms, 0);
    logf_("Slippi online: %d extra frames run to catch up, %d dropped to wait for the opponent\n",
          (int) on.advances, (int) on.dropped, 0);
    on.active = 0;
    group_tag_active = 0;
    if (on.nplayers > 0) {
        mp_platform_slippi_net_game_end();   /* a group goes back to its lobby: the host reopens the doors and the stage select */
    }
}

int mp_slippi_online_active(void)
{
    return on.active;
}
