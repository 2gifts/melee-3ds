#include <dolphin/vi.h>
#include <dolphin/pad.h>
#include "native.h"
#include "../include/frame_phase.h"
static VIRetraceCallback pre,post;static u32 retraces,pad_spec=5;static GXRenderModeObj mode;static void*framebuffer;static BOOL black;
extern void mp_engine_poll(void);
static u32 last_retrace;static int vi_initialized;
void VIInit(void){last_retrace=mp_platform_ticks();vi_initialized=1;}
/* Retraces follow the top screen's VBlank (59.83 Hz; the GameCube's NTSC VI
 * ran at 59.94 Hz), so game steps and displayed frames share one clock and a
 * capped frame rate stays evenly paced. A free-running 60.00 Hz timer drifted
 * against the LCD by one frame every ~6 s. Before the renderer's VBlank count
 * starts, or if it stalls for 6 periods, the timer paces retraces instead. */
static u32 last_vblank;static int vblank_paced;
void mp_vi_poll_at(u32 now){
    if(!vi_initialized)return;
    u32 vblank=mp_platform_vblank_count();unsigned n=0;
    if(vblank!=last_vblank){
        n=vblank-last_vblank;
        if(last_vblank&&!vblank_paced){vblank_paced=1;n=1;}
        last_vblank=vblank;
        if(!vblank_paced)n=0;
    }
    if(vblank_paced){
        if(n)last_retrace=now;
        else if(now-last_retrace>=6*675000)vblank_paced=0;
    }
    if(!vblank_paced){
        if(now-last_retrace<675000)return;
        last_retrace+=((now-last_retrace)/675000)*675000;n=1;
    }
    /* A poll late by more than one VBlank still steps the game once per
     * VBlank, up to two, as the original pad queue would have. */
    if(n>2)n=2;
    while(n--){++retraces;if(pre)pre(retraces);if(post)post(retraces);}
}
VIRetraceCallback VISetPreRetraceCallback(VIRetraceCallback cb){VIRetraceCallback old=pre;pre=cb;return old;}
VIRetraceCallback VISetPostRetraceCallback(VIRetraceCallback cb){VIRetraceCallback old=post;post=cb;return old;}
void VIWaitForRetrace(void){
    extern void mp_platform_idle(void);extern u32 mp_gx_fifo_state[];
    u32 before=retraces,site=mp_gx_fifo_state[9];if(!site)mp_gx_fifo_state[9]=4; /* stall report: retrace wait */
    /* Spare time, unless a recorded frame is still being rendered: then the
     * renderer is behind, and that is why there is no free frame buffer. */
    unsigned phase=mp_platform_frame_phase(MP_PHASE_SPARE);
    while(retraces==before){
        int behind=__atomic_load_n(&mp_gx_fifo_state[7],__ATOMIC_ACQUIRE)!=mp_gx_fifo_state[6]; /* frames done, recorded */
        mp_platform_frame_phase(behind?MP_PHASE_RENDERER:MP_PHASE_SPARE);
        mp_engine_poll();mp_platform_idle();
    }
    mp_platform_frame_phase(phase);
    mp_gx_fifo_state[9]=site;
}
u32 VIGetRetraceCount(void){return retraces;}u32 VIGetTvFormat(void){return 0;}u32 VIGetDTVStatus(void){return 0;}
void VIConfigure(GXRenderModeObj*m){mode=*m;}void VISetBlack(BOOL b){black=b;}void VIFlush(void){}void VISetNextFrameBuffer(void*p){framebuffer=p;}
BOOL PADInit(void){return 1;}
/* Custom buttons apply only in an unpaused match: a VS-type, sudden-death,
 * Training or Camera Mode scene with no pause flags (pause menu, Training
 * menu, GAME! freeze, event pauses). Menus keep the standard layout. */
u32 PADRead(PADStatus*p){
    extern unsigned mp_bottom_scene;extern int gm_801A4624(void);
    unsigned scene=mp_bottom_scene;
    mp_platform_pad_battle((scene==2||scene==3||scene==4||scene==44)&&!gm_801A4624());
    mp_platform_pad(p);return PAD_CHAN0_BIT;}
void PADSetSpec(u32 s){pad_spec=s;}unsigned long PADGetSpec(void){return pad_spec;}
void PADSetSamplingRate(unsigned long n){(void)n;}int PADReset(unsigned long mask){(void)mask;return 1;}BOOL PADRecalibrate(u32 mask){(void)mask;return 1;}
void PADControlMotor(s32 chan,u32 command){(void)chan;(void)command;}
