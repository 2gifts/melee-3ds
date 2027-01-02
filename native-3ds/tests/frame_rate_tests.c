/* What a drawn frame costs, and the frame-rate cap, driven as game.c and the
 * game's main loop do. Times in ms. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef unsigned u32;
static double now; /* ms */
static u32 vblank;
static u32 C3D_FrameCounter(int id) { (void) id; return vblank; }
unsigned mp_native_ticks(void) { return (unsigned) (unsigned long long) (now * 40500.0 + 4294900000.0); } /* wraps early on */
static char last_report[256];
void mp_native_log(const char* text) { if (!strncmp(text, "Frame work", 10)) { strcpy(last_report, text); } }
#include "../port/3ds/frame_rate.h"

static const double REFRESH = 1000.0 / 59.83;
static unsigned frames, context;
static double cpu_total, gpu_total;
typedef struct { double step, draw, translator, gpu; } Cost; /* each game step; the rest per drawn frame */
static const Cost light = { 3, 4, 8, 10 };

static void in_phase(unsigned phase, double ms) { mp_native_frame_phase(phase); now += ms; }
/* A drawn frame of SPAN refreshes and STEPS game steps, the first of which waits WAIT. Too slow? */
static unsigned frame(unsigned span, unsigned steps, double wait, Cost c) {
    double start = now, spare;
    for (unsigned i = 0; i < steps; ++i) {
        in_phase(MP_PHASE_NEW_STEP, c.step / 2);
        if (!i && wait) { unsigned old = mp_native_frame_phase(MP_PHASE_PEER); now += wait; assert(old == MP_PHASE_STEP); mp_native_frame_phase(old); }
        now += c.step / 2;
    }
    in_phase(MP_PHASE_OTHER, c.draw);
    cpu_total += c.translator * 1000; gpu_total += c.gpu * 1000;
    frame_work_rendered(&rate_work, (unsigned) cpu_total, (unsigned) gpu_total, 0);
    vblank += span; rate_update(frames++, context);
    /* The rest of its time is spare. */
    spare = span * REFRESH - (now - start);
    in_phase(MP_PHASE_SPARE, spare > 0 ? spare : 0); mp_native_frame_phase(MP_PHASE_OTHER);
    return mp_native_frame_slow();
}
static unsigned run(int n, unsigned span, unsigned steps, double wait, Cost c) { unsigned slow = 0; while (n-- > 0) slow += frame(span, steps, wait, c); return slow; }
/* A new scene starts at 60. */
static void fresh(void) { run(2, 1, 1, 0, light); ++context; frame(1, 1, 0, light); assert(rate_interval == 1); }

int main(void) {
    const Cost slow_engine = { 9, 9, 8, 10 }, slow_translator = { 3, 4, 18, 10 }, slow_gpu = { 3, 4, 8, 18 };
    const Cost slow[] = { slow_engine, slow_translator, slow_gpu };
    assert(rate_mode == MP_RATE_60);
    run(100, 2, 1, 0, slow_gpu); assert(rate_interval == 1 && mp_native_frame_slow()); /* 60 stays 60, but the big screen hears of it */
    mp_native_cycle_rate(); frame(1, 1, 0, light); assert(rate_mode == MP_RATE_AUTO); fresh();

    /* Each of the three can be too slow, and six such frames of 30 cap it. */
    for (int i = 0; i < 3; ++i) {
        assert(run(5, 2, 1, 0, slow[i]) == 5 && rate_interval == 1);
        assert(frame(2, 1, 0, slow[i]) && rate_interval == 2); fresh();
        for (int j = 0; j < 300; ++j) { if (j % 6) frame(1, 1, 0, light); else frame(2, 1, 0, slow[i]); assert(rate_interval == 1); } fresh();
        /* On time is never too slow. */
        assert(!run(100, 1, 1, 0, slow[i])); fresh();
        /* A poor connection on top does not hide it. */
        run(6, 3, 2, 12, slow[i]); assert(rate_interval == 2); fresh();
        run(6, 2, 2, 1, slow[i]); assert(rate_interval == 2); fresh();
    }

    /* Waits for another console alone: never, however long or often. */
    for (double wait = 1; wait < 600; wait *= 1.5) {
        unsigned span = 1 + (unsigned) ((wait + 2 * light.step + light.draw) / REFRESH);
        assert(!run(300, span + 1, 2, wait, light) && rate_interval == 1);
    }
    fresh();
    /* Nor the steps to catch up on, in any number of frames after it: 4 of
     * them cost 20 ms, but the console only has to manage one per frame. */
    { Cost steps = { 4, 4, 8, 10 }; frame(5, 1, 70, steps);
      for (int i = 0; i < 20; ++i) assert(!frame(2, 4, 0, steps)); assert(rate_interval == 1);
      /* Steps that are too slow one by one are. */
      steps.step = 13; assert(frame(3, 2, 0, steps)); } fresh();

    /* Waiting for the renderer is work: it is how one that is slow only as a
     * whole shows. But the frame after a wait for another console overlaps
     * the one before, and has to wait for it. */
    { FrameWork w = { 0 }; unsigned t = 0;
      for (int i = 0; i < 4; ++i) { /* frame 1 waits for a console, and every frame 11 ms for the renderer */
          frame_work_phase(&w, t, MP_PHASE_NEW_STEP);
          if (i == 1) { frame_work_phase(&w, t, MP_PHASE_PEER); t += 20 * 40500; frame_work_phase(&w, t, MP_PHASE_STEP); }
          t += 3 * 40500; frame_work_phase(&w, t, MP_PHASE_OTHER); t += 4 * 40500;
          frame_work_phase(&w, t, MP_PHASE_RENDERER); t += 11 * 40500; frame_work_phase(&w, t, MP_PHASE_OTHER);
          assert(frame_work_finish(&w, t, 2, 1) == (i == 0 || i == 3)); assert(w.engine_us == (i == 0 || i == 3 ? 18000 : 7000)); } }

    /* A translator of 9 ms that then waits 10 ms for the GPU: too slow only as
     * a whole. Waits for a console in every frame do not hide that, but once
     * is only the overlap, and without them the engine's own wait tells. */
    { FrameWork w = { 0 }; unsigned t = 0, cpu = 0, gpu = 0, wait = 0;
      static const struct { int peer, gpu_wait, slow; } f[] = { { 1, 0, 0 }, { 1, 10, 0 }, { 1, 0, 0 }, { 0, 10, 0 }, { 1, 10, 1 }, { 1, 10, 1 }, { 0, 10, 1 }, { 0, 10, 0 } };
      for (unsigned i = 0; i < sizeof(f) / sizeof(f[0]); ++i) {
          frame_work_phase(&w, t, MP_PHASE_NEW_STEP);
          if (f[i].peer) { frame_work_phase(&w, t, MP_PHASE_PEER); t += 40500; frame_work_phase(&w, t, MP_PHASE_STEP); }
          t += 5 * 40500; frame_work_phase(&w, t, MP_PHASE_OTHER);
          frame_work_rendered(&w, cpu += 9000, gpu += 12000, wait += f[i].gpu_wait * 1000);
          assert(frame_work_finish(&w, t, 2, 1) == f[i].slow); } }

    /* Just below and above the limit, at either cap. */
    { Cost c = light; c.gpu = 15.6; assert(!frame(2, 1, 0, c)); c.gpu = 15.8; assert(frame(2, 1, 0, c)); }
    /* Nor do frames made late by preparing models in a pause. */
    for (int i = 0; i < 20; ++i) { rate_preparing = 3; frame(2, 1, 0, slow_gpu); assert(rate_interval == 1); } fresh();
    run(6, 2, 1, 0, slow_gpu); assert(rate_interval == 2);
    assert(!frame(2, 2, 0, slow_gpu) && !frame(3, 2, 20, slow_gpu)); /* at 30 it keeps up */
    { Cost c = light; c.gpu = 33; assert(frame(3, 2, 0, c)); } fresh();

    /* Rendering runs behind: no frame finished since the last look leaves the
     * answer, and two are shared out. A half-written total is not read. */
    { FrameWork w = { 0 };
      frame_work_rendered(&w, 9000, 18000, 0); assert(frame_work_finish(&w, 0, 2, 1) && w.gpu_us == 18000 && w.translator_us == 9000);
      assert(frame_work_finish(&w, 0, 2, 1) && w.gpu_us == 18000);
      frame_work_rendered(&w, 19000, 28000, 0); frame_work_rendered(&w, 27000, 38000, 0);
      w.render_serial++; frame_work_finish(&w, 0, 2, 1); assert(w.gpu_us == 18000); w.render_serial--;
      assert(!frame_work_finish(&w, 0, 2, 1) && w.gpu_us == 10000 && w.translator_us == 9000); }

    /* Capped for its own slowness, waits do not keep it there: three reports
     * with headroom, after the one that still covers 60, bring 60 back. */
    run(6, 2, 1, 0, slow_gpu); assert(rate_interval == 2);
    for (int i = 0; i < 4; ++i) { assert(rate_interval == 2); rate_publish(5, 5, 5); run(60, 3, 2, 20, light); }
    assert(rate_interval == 1 && rate_state() == MP_RATE_AUTO * 2);
    /* Not with any of the three too busy, nor if the second drop comes within
     * 10 s of the return. A return in the last scene (just above) is over. */
    fresh(); run(6, 2, 1, 0, slow_gpu); assert(rate_interval == 2);
    for (int i = 0; i < 30; ++i) { rate_publish(i % 3 == 0 ? 22 : 5, i % 3 == 1 ? 13.5f : 5, i % 3 == 2 ? 13.5f : 5); run(60, 2, 2, 0, light); assert(rate_interval == 2); }
    for (int i = 0; i < 3; ++i) { rate_publish(21, 12.5f, 12.5f); run(60, 2, 2, 0, light); }
    assert(rate_interval == 1);
    run(6, 2, 1, 0, slow_gpu); assert(rate_interval == 2);
    for (int i = 0; i < 30; ++i) { rate_publish(5, 5, 5); run(60, 2, 2, 0, light); assert(rate_interval == 2); }
    fresh();
    run(120, 2, 1, 10, light); assert(strstr(last_report, "late=60 too slow=0") && strstr(last_report, "gpu=10.00") && strstr(last_report, "waited for consoles 600.00"));
    puts("Frame rate: work per frame, waits for other consoles and the cap checked");
    return 0;
}
