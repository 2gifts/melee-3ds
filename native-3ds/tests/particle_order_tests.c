/* Two consoles run the same frames but draw different ones. Their particles
 * must run in the same order, since each takes random numbers as it runs.
 * Run by tools/test_particle_order.py, which provides particle_sort.inc. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int32_t s32;
typedef uint32_t u32;
typedef uint8_t u8;
#define STATIC_ASSERT(x) (void) 0   /* the original's 32-bit pointer sizes */

typedef struct HSD_Particle {
    struct HSD_Particle* next;
    u32 kind;
    int id;
} HSD_Particle;
typedef struct { HSD_Particle* head; HSD_Particle* tail; } psdisp_ParticleSortBucket;

/* One set of lists; each console's are swapped in while it runs. */
static u8 HSD_PSDisp_8040C360[16];
static HSD_Particle* hsd_804D0908[16];
static HSD_Particle* particle_list[17];
#include "particle_sort.inc"

#define LINKS 3
typedef struct {
    u8 sorted[16];
    HSD_Particle* head[16];
    HSD_Particle* non_edge[17];
    u8 draw;
} Console;

static void enter(const Console* c)
{
    memcpy(HSD_PSDisp_8040C360, c->sorted, sizeof c->sorted);
    memcpy(hsd_804D0908, c->head, sizeof c->head);
    memcpy(particle_list, c->non_edge, sizeof c->non_edge);
}
static void leave(Console* c)
{
    memcpy(c->sorted, HSD_PSDisp_8040C360, sizeof c->sorted);
    memcpy(c->head, hsd_804D0908, sizeof c->head);
    memcpy(c->non_edge, particle_list, sizeof c->non_edge);
}

/* A drawn frame, as psDispParticles: a new number, then the edge particles'
 * pass and the others'. */
static void draw(Console* c)
{
    HSD_Particle *all, *rest;
    int link, pass;
    c->draw = c->draw < 0xFF ? c->draw + 1 : 1;
    for (pass = 0; pass < 2; pass++) {
        for (link = 0; link < LINKS; link++) {
            particleSort(link, c->draw, &all, &rest);
        }
    }
}

static void add(int link, int id, u32 kind)
{
    HSD_Particle* p = malloc(sizeof *p);
    p->id = id;
    p->kind = kind;
    p->next = hsd_804D0908[link];
    hsd_804D0908[link] = p;
}
/* Every particle runs: some end, some change kind. */
static void run(int frame)
{
    int link;
    for (link = 0; link < LINKS; link++) {
        HSD_Particle** at = &hsd_804D0908[link];
        while (*at != NULL) {
            HSD_Particle* p = *at;
            unsigned r = (unsigned) (p->id * 7919 + frame * 104729) >> 3;
            if (r % 11 == 0) {
                *at = p->next;
                free(p);
                continue;
            }
            if (r % 13 == 0) {
                p->kind ^= 0x02000008u;
            }
            at = &p->next;
        }
    }
}

static int same(const Console* a, const Console* b)
{
    int link;
    for (link = 0; link < LINKS; link++) {
        const HSD_Particle *p = a->head[link], *q = b->head[link];
        for (; p != NULL && q != NULL; p = p->next, q = q->next) {
            if (p->id != q->id || p->kind != q->kind) {
                return 0;
            }
        }
        if (p != q) {
            return 0;
        }
    }
    return 1;
}

/* Frames until the two consoles differ (0: never). a draws every frame, as the
 * GameCube; b only some. */
static int play(int sort_every_frame, int frames)
{
    static Console a, b;
    Console* both[2] = { &a, &b };
    int frame, i, k, id = 0, differ = 0;
    memset(&a, 0, sizeof a);
    memset(&b, 0, sizeof b);
    b.draw = 0x7B;
    for (frame = 1; frame <= frames && !differ; frame++) {
        int count = rand() % 6, links[6];
        u32 kinds[6];
        for (k = 0; k < count; k++) {
            links[k] = rand() % LINKS;
            kinds[k] = (u32) (rand() & 7) << 25 | (rand() & 1 ? 8u : 0u);
        }
        for (i = 0; i < 2; i++) {
            enter(both[i]);
            for (k = 0; k < count; k++) {
                add(links[k], id + k, kinds[k]);
            }
            run(frame);
            if (sort_every_frame) {
                mp_particles_sort();
            }
            if (i == 0 || rand() % 3 == 0) {
                draw(both[i]);
            }
            leave(both[i]);
        }
        id += count;
        /* What the next frame runs. */
        differ = same(&a, &b) ? 0 : frame;
    }
    for (i = 0; i < 2; i++) {
        for (k = 0; k < LINKS; k++) {
            HSD_Particle* p = both[i]->head[k];
            while (p != NULL) {
                HSD_Particle* next = p->next;
                free(p);
                p = next;
            }
        }
    }
    return differ;
}

int main(void)
{
    int round, at;
    srand(1);
    /* The bug this is for: without the sort the order soon differs. */
    if (play(0, 1000) == 0) {
        puts("particle order: FAIL: the test no longer shows the original problem");
        return 1;
    }
    for (round = 0; round < 50; round++) {
        at = play(1, 1000);
        if (at != 0) {
            printf("particle order: FAIL: the consoles differ from frame %d\n", at);
            return 1;
        }
    }
    puts("Particles run in the same order whichever frames are drawn: PASS");
    return 0;
}
