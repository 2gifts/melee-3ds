#ifndef MP_GX_SLEEPER_H
#define MP_GX_SLEEPER_H
/* The two threads of the GX FIFO, as they sleep and wake each other
 * (port/engine/gx_fifo.c, port/3ds/gx_thread.c). */
enum {
    MP_GX_TRANSLATOR, /* waiting for commands */
    MP_GX_ENGINE,     /* waiting for FIFO space or a finished frame */
    MP_GX_SLEEPERS
};
#endif
