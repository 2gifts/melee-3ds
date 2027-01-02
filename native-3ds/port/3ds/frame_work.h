#ifndef MP_FRAME_WORK_H
#define MP_FRAME_WORK_H
/* Was a drawn frame late because this console is too slow?
 *
 * Late alone does not tell: online and in group play the game also stands
 * still until the other consoles' controls arrive, and then catches up on
 * several game steps. So this adds up the work of each drawn frame, and a late
 * frame was too slow only if that work does not fit into its time.
 *
 * Three things run side by side, and the longest decides:
 * - the engine thread, without spare time and waits for other consoles. Waiting
 *   for the renderer counts: that is how a slow one holds the engine up. But
 *   not in a frame with a wait for another console or the one after it: that
 *   starts at once, while the one before is still being rendered. Of the game
 *   steps, only as many count as the frame should have had.
 * - the translator thread, and the GPU. A wait for another console gives them
 *   time to finish, so the engine may not notice that they are too slow.
 * In those frames without the engine's wait for the renderer, the translator's
 * time with its own wait for the GPU stands in for it: both may fit alone, but
 * not one after the other. Two frames in a row must be over, as the overlap
 * makes one longer and the other shorter.
 *
 * No 3DS calls here: tools/test_frame_rate.py runs it on the PC. */
#include <stdint.h>
#include "../include/frame_phase.h"

#define WORK_TICKS_PER_MS 40500u /* mp_native_ticks */
#define WORK_REFRESH_US 16715u   /* top screen, 59.83 Hz */
/* Waits end up to 1 ms late (mp_native_idle), and a frame starts with one. */
#define WORK_SLACK_US 1000u

typedef struct {
    /* Engine thread: the frame so far. */
    uint32_t since,ticks[MP_PHASES];unsigned phase,steps,peer_before;
    /* Written by the thread that renders, once per drawn frame: running totals.
     * The serial is odd during a write, and grows by 2 per frame. */
    uint32_t render_serial,render_cpu_us,render_gpu_us,render_wait_us;
    /* Engine thread: the totals last seen. */
    uint32_t seen_serial,seen_cpu_us,seen_gpu_us,seen_wait_us;
    /* The last finished frame, in us. */
    uint32_t engine_us,translator_us,gpu_us,peer_us;
    uint32_t render_us,render_before_us; /* translator and its wait for the GPU, this frame and the one before */
} FrameWork;

static inline uint32_t work_us(uint32_t ticks){return(uint32_t)((uint64_t)ticks*1000/WORK_TICKS_PER_MS);}
/* Engine thread: NOW (mp_native_ticks) begins PHASE. Returns the one it ends. */
static inline unsigned frame_work_phase(FrameWork*w,uint32_t now,unsigned phase){
    unsigned old=w->phase;
    w->ticks[old]+=now-w->since;w->since=now;
    if(phase==MP_PHASE_NEW_STEP){++w->steps;phase=MP_PHASE_STEP;}
    w->phase=phase;return old;
}
/* Rendering thread, per drawn frame: total work so far of itself and the GPU,
 * and its total wait for the GPU. */
static inline void frame_work_rendered(FrameWork*w,uint32_t cpu_us,uint32_t gpu_us,uint32_t wait_us){
    __atomic_add_fetch(&w->render_serial,1,__ATOMIC_SEQ_CST);
    __atomic_store_n(&w->render_cpu_us,cpu_us,__ATOMIC_SEQ_CST);
    __atomic_store_n(&w->render_gpu_us,gpu_us,__ATOMIC_SEQ_CST);
    __atomic_store_n(&w->render_wait_us,wait_us,__ATOMIC_SEQ_CST);
    __atomic_add_fetch(&w->render_serial,1,__ATOMIC_SEQ_CST);
}
/* Engine thread, at the end of a drawn frame that was meant to take INTERVAL
 * refreshes and took SPAN: was it late because of its work? */
static inline int frame_work_finish(FrameWork*w,uint32_t now,unsigned span,unsigned interval){
    frame_work_phase(w,now,w->phase);
    uint32_t step=w->ticks[MP_PHASE_STEP];
    if(w->steps>interval)step=step/w->steps*interval;
    unsigned peer=w->ticks[MP_PHASE_PEER]!=0,overlap=peer||w->peer_before;
    w->engine_us=work_us(w->ticks[MP_PHASE_OTHER]+step+(overlap?0:w->ticks[MP_PHASE_RENDERER]));
    w->peer_us=work_us(w->ticks[MP_PHASE_PEER]);w->peer_before=peer;
    for(unsigned i=0;i<MP_PHASES;++i)w->ticks[i]=0;
    w->steps=0;
    /* Rendering runs up to a frame behind: this is the work of the frames
     * finished since the last look. Without one, or during a write, the last
     * answer stands. */
    uint32_t serial=__atomic_load_n(&w->render_serial,__ATOMIC_SEQ_CST);
    uint32_t cpu=__atomic_load_n(&w->render_cpu_us,__ATOMIC_SEQ_CST),gpu=__atomic_load_n(&w->render_gpu_us,__ATOMIC_SEQ_CST),wait=__atomic_load_n(&w->render_wait_us,__ATOMIC_SEQ_CST);
    if(!(serial&1)&&serial!=w->seen_serial&&serial==__atomic_load_n(&w->render_serial,__ATOMIC_SEQ_CST)){
        uint32_t frames=(serial-w->seen_serial)/2;
        w->translator_us=(cpu-w->seen_cpu_us)/frames;w->gpu_us=(gpu-w->seen_gpu_us)/frames;
        w->render_before_us=w->render_us;w->render_us=w->translator_us+(wait-w->seen_wait_us)/frames;
        w->seen_serial=serial;w->seen_cpu_us=cpu;w->seen_gpu_us=gpu;w->seen_wait_us=wait;
    }
    uint32_t limit=interval*WORK_REFRESH_US-WORK_SLACK_US;
    return span>interval&&(w->engine_us>limit||w->translator_us>limit||w->gpu_us>limit||
                          (overlap&&w->render_us>limit&&w->render_before_us>limit));
}
#endif
