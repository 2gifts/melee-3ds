/* How fast full models are prepared in a pause (port/3ds/pause_pace.h). */
#include <assert.h>
#include <stdio.h>
#include "../port/3ds/pause_pace.h"

/* A console where a unit of cost takes RATE/1000 us, whose paused frames take
 * BASE us without preparing. The rendering side reports LAG frames late.
 * Returns the frames needed for WORK; *late counts those over their time. */
static unsigned run(uint32_t rate, uint32_t base, uint32_t work, unsigned lag, unsigned* late)
{
    PausePace p = {0}; PaceSide engine = {base / 2, 0, 0, 0}, render = {base, 0, 0, 0};
    uint32_t sent[400] = {0}, budget = pace_step(&p, &engine, &render, 0, 1, 0);
    *late = 0;
    for (unsigned n = lag; n < 400; ++n) {
        uint32_t cost = budget < work ? budget : work, us = (uint32_t) ((uint64_t) cost * rate / 1000);
        sent[n] = cost; work -= cost;
        unsigned over = base + us > PACE_REFRESH_US; *late += over;
        engine.prepare_us = us / 4; engine.work_us = base / 2 + us / 4; engine.total_us += us / 4; engine.total_cost += cost;
        uint32_t seen = sent[n - lag], seen_us = (uint32_t) ((uint64_t) seen * rate / 1000);
        render.prepare_us = seen_us; render.work_us = base + seen_us; render.total_us += seen_us; render.total_cost += seen;
        if (!work) return n - lag + 1;
        budget = pace_step(&p, &engine, &render, over, 1, 0);
    }
    assert(!"never ends"); return 0;
}
int main(void)
{
    unsigned late, light, busy;
    /* Costs guessed twice too high: 120 ms of work, about 9 ms free per frame. */
    light = run(500, 6000, 240000, 1, &late); assert(late == 0 && light >= 14 && light <= 19);
    /* A busier scene takes longer, and is not late either. */
    busy = run(500, 11000, 240000, 1, &late); assert(late == 0 && busy > light);
    /* Costs guessed too low: late once or twice, until that was measured. */
    run(2000, 6000, 60000, 1, &late); assert(late >= 1 && late <= 3);
    /* No time at all: it still ends. */
    run(1000, 20000, 60000, 1, &late);
    /* At 30 frames a second there is more room. */
    PaceSide side = {12000, 0, 0, 0}; assert(pace_room(&side, 2) > pace_room(&side, 1) + 16000);
    /* Late frames in a row halve it each time; one in time ends that. */
    PausePace p = {0}; side.work_us = 10000; side.prepare_us = 4000;
    uint32_t a = pace_step(&p, &side, &side, 0, 1, 0), b = pace_step(&p, &side, &side, 1, 1, 0), c = pace_step(&p, &side, &side, 1, 1, 0);
    assert(b == a / 2 && c == a / 4 && pace_step(&p, &side, &side, 0, 1, 0) == 2 * c && pace_step(&p, &side, &side, 0, 1, 0) >= a - 4);
    /* Late without preparing anything was the scene (the GPU). */
    side.work_us = 6000; side.prepare_us = 0; assert(pace_step(&p, &side, &side, 1, 1, 0) >= a - 4);
    /* Late because of the GPU: no less room, but no more either. */
    { PausePace q = {0}, r = {0}; side.work_us = 10000; unsigned b = pace_step(&q, &side, &side, 0, 1, 15000);
      assert(pace_step(&r, &side, &side, 1, 1, 18000) == b); side.work_us = 6000; }
    /* The slower side decides. */
    PaceSide slow = {6000, 0, 20000, 10000};
    slow.total_us *= 4; slow.total_cost *= 4;
    assert(pace_step(&p, &side, &slow, 0, 1, 0) == a / 2 && pace_step(&p, &slow, &side, 0, 1, 0) == a / 2);
    /* Nearly free so far: it grows, but only step by step. */
    PaceSide cheap = {6000, 0, 100, 40000}; p = (PausePace) {0}; p.cost = 3000;
    assert(pace_step(&p, &cheap, &cheap, 0, 1, 0) == 6000 && pace_step(&p, &cheap, &cheap, 0, 1, 0) == 12000);
    puts("pause pace: ok");
    return 0;
}
