/* The random first stage (plain C: tests/slippi_stage_tests.c). */
#ifndef SLIPPI_STAGE_POOL_H
#define SLIPPI_STAGE_POOL_H
#include <stdint.h>

/* A stage's bit in the locked mask: external ids 1 to 32. */
static inline uint32_t slippi_stage_bit(int id) { return id >= 1 && id <= 32 ? 1u << (id - 1) : 0u; }

/* Dolphin's getRandomStage, without the stages this save has not unlocked: no
 * repeat until all were drawn. used: the pool entries drawn so far. A pool
 * with nothing unlocked is drawn from whole, as a stage has to be sent. */
static inline int slippi_stage_pick(const uint8_t *pool, int count, uint32_t locked, unsigned *used, uint32_t random)
{
    unsigned open = 0;
    int i, left = 0, pick;
    if (count > 16) count = 16;
    for (i = 0; i < count; i++)
        if (!(locked & slippi_stage_bit(pool[i]))) open |= 1u << i;
    if (!open) open = (1u << count) - 1;
    if (!(open & ~*used)) *used = 0;
    open &= ~*used;
    for (i = 0; i < count; i++) left += open >> i & 1;
    if (!left) return 0x1F;   /* an empty pool: Battlefield */
    pick = (int) (random % (uint32_t) left);
    for (i = 0; i < count; i++)
        if ((open >> i & 1) && pick-- == 0) break;
    *used |= 1u << i;
    return pool[i];
}

#endif
