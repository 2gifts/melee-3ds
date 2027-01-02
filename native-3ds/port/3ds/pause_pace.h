#ifndef MP_PAUSE_PACE_H
#define MP_PAUSE_PACE_H
/* How much of the full fighter models one paused frame prepares
 * (port/engine/pause_models.c): what the frame has time for.
 *
 * The engine only knows a rough cost of each part before it is drawn. The time
 * that parts really took, on the engine thread and on the rendering side, which
 * work side by side, tells what a unit of cost is worth on this console. The
 * rest of a frame's work is what the next one will have too, and what is left
 * of its time may be used. The GPU works beside them and does not count. A
 * frame that prepared something and was late halves that, again for each one
 * that follows, as not all work is seen here. It at most doubles from one frame to
 * the next: a few cheap parts do not make the others cheap.
 *
 * No 3DS calls here: tests/pause_pace_tests.c runs it on the host. */
#include <stdint.h>
#define PACE_REFRESH_US 16715u
#define PACE_SLACK_US 2000u  /* left free */
#define PACE_LEAST_US 2000u  /* used even if nothing seems left, */
#define PACE_LATE_US 1000u   /* and this much after late frames, or it would never end */
#define PACE_FIRST_RATE 1000u /* us per 1000 of cost, before anything was measured */
#define PACE_MEASURED 20000u  /* cost to have seen before the measured rate counts */

/* One side: the work of its last frame, and of that the preparing; running
 * totals of the time and the cost of what was prepared. */
typedef struct { uint32_t work_us, prepare_us, total_us, total_cost; } PaceSide;
typedef struct { unsigned late; /* in a row */ uint32_t rate, room_us, cost; } PausePace; /* zeroed for each pause */

static inline uint32_t pace_rate(const PaceSide* s)
{
    if (s->total_cost < PACE_MEASURED) return PACE_FIRST_RATE;
    uint32_t rate = (uint32_t) ((uint64_t) s->total_us * 1000 / s->total_cost);
    return rate < 50 ? 50 : rate > 5000 ? 5000 : rate;
}
static inline uint32_t pace_room(const PaceSide* s, unsigned interval)
{
    uint32_t limit = interval * PACE_REFRESH_US - PACE_SLACK_US;
    uint32_t other = s->work_us > s->prepare_us ? s->work_us - s->prepare_us : 0;
    return other + PACE_LEAST_US < limit ? limit - other : PACE_LEAST_US;
}
/* Once per frame of a pause. late: the last one was. Returns the cost the next may have. */
static inline uint32_t pace_step(PausePace* p, const PaceSide* engine, const PaceSide* render, unsigned late, unsigned interval, uint32_t gpu_us)
{
    /* The GPU needed longer than that: the scene made it late, not this. The
     * room stays that of one interval, so that as many frames as can are on time. */
    if (gpu_us > interval * PACE_REFRESH_US) late = 0;
    /* Late with hardly anything prepared: that was the scene too. */
    if (engine->prepare_us < PACE_LATE_US && render->prepare_us < PACE_LATE_US) late = 0;
    p->late = late ? p->late + 1 : 0;
    unsigned halves = p->late < 4 ? p->late : 4;
    const PaceSide* sides[2] = {engine, render};
    uint32_t best = UINT32_MAX;
    for (unsigned i = 0; i < 2; ++i) {
        uint32_t room = pace_room(sides[i], interval) >> halves, rate = pace_rate(sides[i]);
        if (room < PACE_LATE_US) room = PACE_LATE_US;
        uint32_t cost = (uint32_t) ((uint64_t) room * 1000 / rate);
        if (cost < best) best = cost, p->rate = rate, p->room_us = room;
    }
    if (p->cost != 0 && best > 2 * p->cost) best = 2 * p->cost;
    return p->cost = best;
}
#endif
