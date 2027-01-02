/* The random seed of each online frame (see slippi_seed.h).
 *
 * A player could hold an input until a known good seed comes up and so choose
 * the result of a random special. The frame someone presses B with the stick
 * toward one of those specials therefore mixes in random bits that the other
 * player sent with their inputs for that same frame. */
#include <slippi_seed.h>

#define BUTTON_B 0x0200
#define SIDE_B_MIN_STICK_X 48
#define DOWN_B_MAX_STICK_Y (-44)

enum { GAME_AND_WATCH = 0x3, LUIGI = 0x7, PEACH = 0xC };

void mp_seed_reset(MPSeedHistory* h)
{
    int i;
    for (i = 0; i < MP_SEED_HISTORY; i++) {
        h->b_held[i] = h->seed_bits[i] = 0;
    }
}

/* Can this press come out as a hammer, a misfire or a turnip? */
static int rolls(const MPSeedPad* pad)
{
    switch (pad->character) {
    case PEACH:
        return pad->stick_y <= DOWN_B_MAX_STICK_Y;
    case GAME_AND_WATCH:
    case LUIGI:
        return pad->stick_x >= SIDE_B_MIN_STICK_X || pad->stick_x <= -SIDE_B_MIN_STICK_X;
    default:
        return 0;
    }
}

void mp_seed_frame(MPSeedHistory* h, int frame, const MPSeedPad pads[MP_SEED_PORTS])
{
    unsigned before = h->b_held[(frame - 1) & (MP_SEED_HISTORY - 1)];
    unsigned held = 0, rolling = 0, used, bits = 0;
    int i;
    for (i = 0; i < MP_SEED_PORTS; i++) {
        unsigned port = 1u << i;
        if (!(pads[i].buttons & BUTTON_B)) {
            continue;
        }
        held |= port;
        if (!(before & port) && rolls(&pads[i])) {
            rolling |= port;
        }
    }
    if (rolling != 0) {
        /* Everyone's but the roller's own; everyone's when several roll. */
        used = (rolling & (rolling - 1)) ? 0xFu : 0xFu & ~rolling;
        for (i = 0; i < MP_SEED_PORTS; i++) {
            if (used & (1u << i)) {
                bits ^= pads[i].rng_bits;
            }
        }
    }
    h->b_held[frame & (MP_SEED_HISTORY - 1)] = (unsigned char) held;
    h->seed_bits[frame & (MP_SEED_HISTORY - 1)] = (unsigned char) bits;
}

void mp_seed_skip_frame(MPSeedHistory* h, int frame)
{
    h->b_held[frame & (MP_SEED_HISTORY - 1)] = h->b_held[(frame - 1) & (MP_SEED_HISTORY - 1)];
    h->seed_bits[frame & (MP_SEED_HISTORY - 1)] = 0;
}

unsigned mp_seed_value(const MPSeedHistory* h, int frame, unsigned rng_offset)
{
    unsigned f = (unsigned) frame;
    unsigned x = ((f << 16) | (f >> 16)) + rng_offset;
    /* murmur3's finalizer: a seed that steps by a fixed amount each frame
     * gives rolls that do too. */
    x ^= x >> 16;
    x *= 0x85EBCA6Bu;
    x ^= x >> 13;
    x *= 0xC2B2AE35u;
    x ^= x >> 16;
    /* After the hash and at the top, so the 256 values spread the rolls evenly. */
    return x ^ ((unsigned) h->seed_bits[frame & (MP_SEED_HISTORY - 1)] << 24);
}
