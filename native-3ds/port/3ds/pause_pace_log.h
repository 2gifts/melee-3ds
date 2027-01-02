/* The measurements behind pause_pace.h, and their log. Part of game.c. */
#include "pause_pace.h"
#define PACE_LOG_FRAMES 90u
typedef struct{u32 time,engine,render,gpu,prepare_engine,prepare_render,cost,budget,rate;u16 textures,geometry;u8 span,late,loading;}PaceLog;
/* Totals at the end of the last rendered frame, as of the same moment as
 * rate_work's (that thread writes, the engine thread reads). */
static volatile u32 pace_render_us,pace_check_us,pace_render_cost,pace_textures,pace_geometry;
static void pause_pace_rendered(void){
    extern volatile unsigned mp_gx_prepare_ticks,mp_gx_prepare_cost,mp_gx_check_ticks; /* BE8 words */
    extern u64 mp_prepare_ticks,mp_check_ticks;extern void mp_renderer_made(unsigned[2]);
    /* Converting happens inside the GX thread's time or beside it, on the render worker. */
    u32 gx=work_us(be32(mp_gx_prepare_ticks)),renderer=(u32)(mp_prepare_ticks/(SYSCLOCK_ARM11/1000000));
    unsigned made[2];mp_renderer_made(made);
    pace_render_us=gx>renderer?gx:renderer;pace_render_cost=be32(mp_gx_prepare_cost);
    /* Checks are work of their frame, but not part of what a cost is worth. */
    gx=work_us(be32(mp_gx_check_ticks));renderer=(u32)(mp_check_ticks/(SYSCLOCK_ARM11/1000000));pace_check_us=gx>renderer?gx:renderer;
    pace_textures=made[0];pace_geometry=made[1];
}
/* Engine thread, once per frame (pause_models.c). REQUEST, BE8 words: paused,
 * a model is being prepared (1) or fades (2: it is drawn twice more), and the totals of ticks and cost spent preparing
 * on the engine thread. Returns the cost the next frame may prepare. */
unsigned mp_native_pause_pace(const u32*request){
    static PausePace pace;static PaceLog log[PACE_LOG_FRAMES];
    static unsigned logged,printed,frame;static u32 engine0,cost0,render0,check0,textures0,geometry0,time0;
    unsigned paused=be32(request[0]),loading=be32(request[1])&1,fading=be32(request[1])&2,budget=0;
    PaceSide engine={rate_work.engine_us,0,work_us(be32(request[2])),be32(request[3])},render={rate_work.translator_us,0,pace_render_us,pace_render_cost};
#ifdef MP_RENDER_WORKER
    extern u64 mp_render_worker_wait_ticks;
#endif
    u32 check=pace_check_us;
    engine.prepare_us=engine.total_us-engine0;render.prepare_us=render.total_us-render0+(check-check0);
    u32 textures=pace_textures,geometry=pace_geometry,now=mp_native_ticks();
    /* A frame that waited for another console says nothing about this one. */
    unsigned late=rate_span>rate_interval&&!rate_work.peer_us;
#ifdef MP_RENDER_WORKER
    /* The worker converts while that thread waits for it. */
    if(mp_render_worker_wait_ticks)render.work_us=rate_work.render_us;
#endif
    if(loading||fading)rate_preparing=3; /* rendering and its report run behind */
    if(!paused)pace=(PausePace){0},frame=0;
    else{
        if(!frame++&&printed>=logged)logged=printed=0;
        budget=pace_step(&pace,&engine,&render,late&&frame>1,rate_interval,rate_work.gpu_us);
        if(frame<=PACE_LOG_FRAMES&&logged==frame-1)
            log[logged++]=(PaceLog){work_us(now-time0),engine.work_us,render.work_us,rate_work.gpu_us,engine.prepare_us,render.prepare_us,engine.total_cost-cost0,budget,pace.rate,
                (u16)(textures-textures0),(u16)(geometry-geometry0),(u8)rate_span,(u8)late,(u8)loading};
    }
    engine0=engine.total_us;cost0=engine.total_cost;render0=render.total_us;check0=check;textures0=textures;geometry0=geometry;time0=now;
    /* Writing it only once it is complete keeps the log out of the measurement. */
    if(!paused||frame>PACE_LOG_FRAMES)for(unsigned i=0;i<2&&printed<logged;++i){
        const PaceLog*l=&log[printed++];char text[240];
        snprintf(text,sizeof(text),"Pause frame %u: %.1f ms, %u retraces%s; engine=%.1f render=%.1f gpu=%.1f ms; preparing engine=%.1f render=%.1f ms cost=%lu; textures +%u geometry +%u; next %lu (rate %lu)%s\n",
            printed,l->time/1000.0,l->span,l->late?" LATE":"",l->engine/1000.0,l->render/1000.0,l->gpu/1000.0,l->prepare_engine/1000.0,l->prepare_render/1000.0,(unsigned long)l->cost,
            l->textures,l->geometry,(unsigned long)l->budget,(unsigned long)l->rate,l->loading?" loading":"");
        mp_native_log(text);
    }
    return budget;
}
