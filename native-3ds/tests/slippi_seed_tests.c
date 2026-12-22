/* Slippi 3.7.0's per-frame seed (port/engine/slippi/seed.c). */
#include <slippi_seed.h>
#include <stdio.h>
#include <string.h>

static int failed;
#define CHECK(x) do { if (!(x)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #x); failed = 1; } } while (0)

static unsigned bits(MPSeedHistory* h, int frame, const MPSeedPad* a, const MPSeedPad* b)
{
    MPSeedPad pads[4];
    memset(pads, 0, sizeof pads);
    pads[2].character = pads[3].character = -1;
    pads[0] = *a;
    pads[1] = *b;
    mp_seed_frame(h, frame, pads);
    return h->seed_bits[frame & 15];
}

int main(void)
{
    MPSeedHistory h;
    MPSeedPad peach = {0x200, 0, -44, 0x12, 0xC}, luigi = {0x200, -48, 0, 0x34, 0x7}, fox = {0x200, 80, -80, 0x56, 0x2};
    MPSeedPad idle_peach = {0, 0, -80, 0x12, 0xC};
    int i;

    mp_seed_reset(&h);
    /* With no bits: murmur3's finalizer (its published fmix32 values). */
    CHECK(mp_seed_value(&h, 0, 0) == 0);
    CHECK(mp_seed_value(&h, 0, 1) == 0x514E28B7u);
    CHECK(mp_seed_value(&h, 1, 0xFFFF0001u) == 0x514E28B7u);   /* rotl(1, 16) + offset == 1 */

    /* One player rolls: the other's bits, never their own. */
    CHECK(bits(&h, 1, &peach, &fox) == 0x56);
    CHECK(mp_seed_value(&h, 1, 0xFFFF0001u) == (0x514E28B7u ^ 0x56000000u));
    /* Still held: no fresh press. Released and pressed again: yes. */
    CHECK(bits(&h, 2, &peach, &fox) == 0);
    CHECK(bits(&h, 3, &idle_peach, &fox) == 0);
    CHECK(bits(&h, 4, &peach, &fox) == 0x56);
    /* Both roll on the same frame: everyone's. */
    mp_seed_reset(&h);
    CHECK(bits(&h, 1, &peach, &luigi) == (0x12 ^ 0x34));
    /* The other port, and G&W to the right. */
    mp_seed_reset(&h);
    luigi.character = 0x3;
    luigi.stick_x = 48;
    CHECK(bits(&h, 1, &fox, &luigi) == 0x56);
    /* Just short of the stick limits, and the wrong direction. */
    mp_seed_reset(&h);
    luigi.stick_x = 47;
    peach.stick_y = -43;
    CHECK(bits(&h, 1, &peach, &luigi) == 0);
    mp_seed_reset(&h);
    luigi.stick_x = -128;
    peach.stick_x = 80;
    CHECK(bits(&h, 1, &peach, &luigi) == 0x12);
    /* The history wraps: 16 frames on, nothing old is left. */
    for (i = 2; i < 40; i++) {
        CHECK(bits(&h, i, &idle_peach, &idle_peach) == 0);
    }
    /* A frame without pads keeps B held and has no bits. */
    mp_seed_reset(&h);
    peach.stick_y = -80;
    CHECK(bits(&h, 1, &fox, &peach) == 0x56);
    mp_seed_skip_frame(&h, 2);
    CHECK(h.seed_bits[2] == 0);
    CHECK(bits(&h, 3, &fox, &peach) == 0);
    puts(failed ? "slippi seed: FAIL" : "slippi seed: ok");
    return failed;
}
