#ifndef MP_FRAME_PHASE_H
#define MP_FRAME_PHASE_H
/* What the engine thread is doing (port/3ds/frame_work.h). */
enum {
    MP_PHASE_OTHER, /* drawing, and everything not named below */
    MP_PHASE_STEP,  /* a game step */
    MP_PHASE_SPARE, /* nothing to do until the next screen refresh */
    MP_PHASE_RENDERER, /* waiting for the renderer to catch up */
    MP_PHASE_PEER,  /* waiting for another console's controls */
    MP_PHASES,
    MP_PHASE_NEW_STEP = MP_PHASES /* begins MP_PHASE_STEP and counts one */
};
#endif
