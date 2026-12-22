/* The random seed of each online frame, as Slippi 3.7.0 makes it
 * (slippi-ssbm-asm: Online/Core/InitOnlinePlay FN_SyncRNG and section 11 of
 * Online/Core/TriggerSendInput). Both games must arrive at the same seed, so
 * this is plain C with no engine state: tests/slippi_seed_tests.c. */
#ifndef MP_SLIPPI_SEED_H
#define MP_SLIPPI_SEED_H

#define MP_SEED_HISTORY 16   /* frames; a power of two */
#define MP_SEED_PORTS 4
#define MP_PAD_RNG_BITS 8    /* the pad byte that carries the sender's random bits */

typedef struct {
    unsigned char b_held[MP_SEED_HISTORY];     /* ports holding B, by frame */
    unsigned char seed_bits[MP_SEED_HISTORY];
} MPSeedHistory;

/* One port's pad for the frame, as given to the game. */
typedef struct {
    unsigned buttons;        /* PADStatus.button */
    signed char stick_x, stick_y;
    unsigned char rng_bits;
    int character;           /* external character id, -1 for nobody */
} MPSeedPad;

void mp_seed_reset(MPSeedHistory* h);
/* Once per frame, before the engine processes it. */
void mp_seed_frame(MPSeedHistory* h, int frame, const MPSeedPad pads[MP_SEED_PORTS]);
/* A frame that ran without an exchange of pads: no bits, B as it was. */
void mp_seed_skip_frame(MPSeedHistory* h, int frame);
unsigned mp_seed_value(const MPSeedHistory* h, int frame, unsigned rng_offset);

#endif
