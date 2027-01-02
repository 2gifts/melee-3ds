#include <3ds.h>
#include <citro3d.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <malloc.h>
#include <math.h>
#define MP_RENDER_WORKER_IMPLEMENTATION
#include "render_worker.h"
#include "alpha_test.h"
#include "texture_storage.h"
#include "texture_decode.h"
#include "texture_repack.h"
#include "texture_index.h"
#include "texture_visibility.h"
#include "cache_lru.h"
#include "efb_rgb565.h"
#include "efb_rgb5a3.h"
#include "scissor.h"
#include "blend_state.h"
#include "audio_trace.h"
#include "log_progress.h"
#include "citro3d_fix.h"
#include "early_queue.h"
#include "vendor/citro3d_internal.h"
extern volatile unsigned mp_translator_site; /* stall report, gx_thread.c */
/* The on-demand GPU probe (gpu_probe.h) is part of every hardware build. */
#if !defined(MP_SMOKE_TEST)&&!defined(MP_GPU_PROBE)
#define MP_GPU_PROBE
#endif
#ifdef MP_GPU_PROBE
static void gpu_probe_bind(int,C3D_Tex*);
#define C3D_TexBind gpu_probe_bind
#else
#define C3D_TexBind mp_native_tex_bind
#endif
#include "../engine/gpu_vertex.h"
#include "../engine/layered_material.h"
#include "../engine/draw_flags.h"
#ifdef MP_SMOKE_TEST
#include "stereo_bounds.h"
#endif
_Static_assert(GPU_L4==10&&GPU_L8==7&&GPU_LA4==9&&GPU_LA8==5&&GPU_RGB565==3&&GPU_RGBA8==0,"Native texture storage format IDs");
_Static_assert(GPU_BLEND_REVERSE_SUBTRACT==2&&GPU_DST_COLOR==4&&GPU_SRC_ALPHA==6&&GPU_DST_ALPHA==8,"Native blend constants");
_Static_assert(GPU_LOGICOP_SET==4&&GPU_LOGICOP_AND_INVERTED==13&&GPU_LOGICOP_OR_INVERTED==15,"Native logic constants");

typedef struct{float p[4],c[4],t[2],n[4];} Vertex;
_Static_assert(sizeof(Vertex)==sizeof(MPGPUVertex),"GPU vertex wire layout");
typedef struct{u32 image,w,h,format,palette,palfmt,palcount,depth,write,func,blend,src,dst,cull,alpha,color_mask,texture_rgb,texture_alpha,wrap_s,wrap_t,gpu,indices,index_count,geometry_id,scissor[4],points,point_size,point_offset,screen_width,layer,overlay,light;float convergence;} Draw;
_Static_assert(sizeof(Draw)==36*4,"GX draw bridge layout");
_Static_assert(__builtin_offsetof(Draw,gpu)==20*4 && __builtin_offsetof(Draw,indices)==21*4 &&
    __builtin_offsetof(Draw,index_count)==22*4 && __builtin_offsetof(Draw,geometry_id)==23*4 &&
    __builtin_offsetof(Draw,layer)==32*4,"Owned draw pointer offsets");
/* uw x vh: texels holding the w x h GX image (w x h except reduced framebuffer copies). */
typedef struct{u32 image,palette,format,palfmt,palcount;C3D_Tex tex;unsigned w,h,uw,vh,levels,hash,generation,frame,source_bytes;int retired;} Texture;
extern const unsigned char mp_shader[];extern const unsigned mp_shader_size;
extern const unsigned char mp_dual_shader[];extern const unsigned mp_dual_shader_size;
extern void mp_native_panic(const char*);extern void mp_native_log(const char*);
static DVLB_s*dvlb,*dual_dvlb;static shaderProgram_s program,point_program,dual_program;static C3D_RenderTarget*target;
extern const unsigned char mp_stereo_shader[],mp_dual_stereo_shader[];
extern const unsigned mp_stereo_shader_size,mp_dual_stereo_shader_size;
static DVLB_s*stereo_dvlb,*stereo_dual_dvlb;
static shaderProgram_s stereo_program,stereo_point_program,stereo_dual_program;
static C3D_RenderTarget*stereo_target,*eye_output[2];
static C3D_RenderTarget*mono_target;
unsigned mp_native_stereo_depth;
static unsigned stereo_active;
#ifdef MP_SMOKE_TEST
volatile unsigned results_capture_disable=1;
#else
#define results_capture_disable 0
#endif
unsigned results_capture_draws,results_capture_vertices;
/* Game simulation may run while PICA finishes the previous frame. The
 * first GPU consumer waits before reusing commands, vertices or textures. */
static unsigned frame_pending;
static unsigned gpu_early_queue_sent;
static unsigned gpu_stream_queue_offset,gpu_stream_queue_full;
#ifndef MP_SMOKE_TEST
#ifdef MP_GPU_PROBE
/* Whole-frame GPU timing needs one submission per frame (gpu_probe.h). */
static unsigned gpu_probe_active;
static void gpu_probe_account(double);
#define gpu_early_queue_disable gpu_probe_active
#else
#define gpu_early_queue_disable 0
#endif
#define gpu_early_queue_bytes 16384
#define gpu_stream_queue_disable 0
#endif
#ifdef MP_SMOKE_TEST
volatile unsigned gpu_pipeline_disable,shader_shortcuts_disable,palette_upload_disable;
volatile unsigned gpu_early_queue_disable=1,gpu_early_queue_bytes=16384;
volatile unsigned gpu_stream_queue_disable=1;
volatile unsigned lighting_uniform_disable;
unsigned lighting_uniform_checks,lighting_uniform_draws[2];
extern const unsigned char mp_light_reference_base[],mp_light_reference_dual[],mp_light_reference_stereo[],mp_light_reference_dual_stereo[];
extern const unsigned mp_light_reference_base_size,mp_light_reference_dual_size,mp_light_reference_stereo_size,mp_light_reference_dual_stereo_size;
static DVLB_s*light_reference_dvlb[4];
static shaderProgram_s light_reference_program[6];
static int light_reference_active=-1;
extern const unsigned char mp_stereo_reuse_shader[];
extern const unsigned mp_stereo_reuse_shader_size;
static DVLB_s*stereo_reuse_dvlb;
static shaderProgram_s stereo_reuse_program;
static shaderProgram_s stereo_reuse_shared_program;
static int stereo_reuse_shared_active=-1;
volatile unsigned stereo_reuse_shared_disable;
volatile unsigned stereo_reuse_disable=1;
volatile unsigned stereo_reuse_parameters_reference;
volatile unsigned stereo_reuse_bounds_reference;
extern int mp_stereo_bounds_reference(const MPStereoBounds*,const float[30][4],const float[4][4],float,float,float);
unsigned stereo_reuse_draws[2],stereo_reuse_vertices[2],stereo_reuse_bounds_bytes;
unsigned stereo_reuse_check_ticks,stereo_reuse_checks;
#endif
static u64 gpu_wait_ticks;
u64 mp_gpu_total_wait_ticks;
u32 mp_gpu_frames_us; /* GPU work of all frames before the current one (wraps) */
static double gpu_draw_ms;
static unsigned gpu_queue_samples,gpu_queue_pending;
#ifdef MP_SMOKE_TEST
static u64 render_bench_gpu_wait;
static double render_bench_gpu_ms;
static unsigned render_bench_gpu_queues;
#endif
static int stereo_failed;
#define OUTPUT_FLAGS (GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8)|GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8))
static int point_program_active;
static int still_active(void); /* still_draw.h */
static shaderProgram_s*still_selected(void);
static unsigned clamped_program_current;
static int clamped_program_active=-1;
static DVLB_s*clamped_dvlb[4];
static shaderProgram_s clamped_program[6];
extern const unsigned char mp_clamped_base[],mp_clamped_dual[],mp_clamped_stereo[],mp_clamped_dual_stereo[];
extern const unsigned mp_clamped_base_size,mp_clamped_dual_size,mp_clamped_stereo_size,mp_clamped_dual_stereo_size;
unsigned clamped_native_draws,clamped_native_vertices;
static void bind_program(int points){
    int changed=points!=point_program_active||clamped_program_active!=(int)clamped_program_current;
#ifdef MP_SMOKE_TEST
    changed|=light_reference_active!=(int)!!lighting_uniform_disable;
    changed|=stereo_reuse_shared_active!=(int)!!stereo_reuse_shared_disable;
#endif
    if(changed){if(point_program_active==2)C3D_TexBind(1,NULL);
        shaderProgram_s*selected=stereo_active?(points==2?&stereo_dual_program:points==1?&stereo_point_program:&stereo_program):(points==2?&dual_program:points==1?&point_program:&program);
#ifdef MP_SMOKE_TEST
        if(lighting_uniform_disable&&points<3)selected=&light_reference_program[(stereo_active?3:0)+points];
        if(points==3)selected=stereo_reuse_shared_disable?&stereo_reuse_program:&stereo_reuse_shared_program;
        light_reference_active=!!lighting_uniform_disable;
        stereo_reuse_shared_active=!!stereo_reuse_shared_disable;
#endif
        if(clamped_program_current&&points<3)selected=&clamped_program[(stereo_active?3:0)+points];
        if(points==4)selected=still_selected();
        C3D_BindProgram(selected);point_program_active=points;clamped_program_active=clamped_program_current;}
}
static int texture_vram_release_one(unsigned cold);
static int stereo_init(void){
    if(stereo_target)return 1;if(stereo_failed)return 0;
    /* Adjacent 240x400 tile regions share a 240x800 render target. Moving
     * the viewport between eyes avoids a framebuffer flush on every draw.
     * Output views borrow VRAM; only stereo_target owns those allocations. */
    /* Normally created at startup (mp_renderer_init), before promoted
     * textures fragment VRAM; a later attempt releases them one at a time. */
    while(!(stereo_target=C3D_RenderTargetCreate(240,800,GPU_RB_RGBA8,(C3D_DEPTHTYPE){.__i=GPU_RB_DEPTH24_STENCIL8}))&&texture_vram_release_one(1));
    if(!stereo_target){
        char text[96];snprintf(text,sizeof(text),"Stereo framebuffer allocation failed; VRAM free=%u\n",(unsigned)vramSpaceFree());
        mp_native_log(text);stereo_failed=1;return 0;
    }
    for(unsigned eye=0;eye<2;++eye){
        C3D_Tex view={0};view.data=(u8*)stereo_target->frameBuf.colorBuf+eye*240*400*4;
        view.width=240;view.height=400;view.fmt=GPU_RGBA8;view.size=240*400*4;
        eye_output[eye]=C3D_RenderTargetCreateFromTex(&view,GPU_TEXFACE_2D,0,(C3D_DEPTHTYPE){.__i=-1});
        if(!eye_output[eye])mp_native_panic("Stereo output allocation failed");
    }
    mp_native_log("Stereo framebuffer ready: two 400x240 views, shared geometry\n");return 1;
}
static Vertex*vertices;static unsigned vertex_count,draw_count,render_vertex_count;
static unsigned frame_draws; /* mp_native_frame_draws: read by the engine thread */
static float(*layer_uv)[2];static int layer_attributes;
#ifdef MP_SMOKE_TEST
unsigned layered_draws;
unsigned shield_draws[2];
unsigned decal_draws,raster_decal_draws;
unsigned mask_draws;
#endif
static u16*indices;static unsigned index_count;
static unsigned flushed_vertices,flushed_indices;
#define COMMAND_BUFFER_BYTES (2*1024*1024)
#define COMMAND_HEADROOM (64*1024)
static unsigned command_barriers,command_peak_bytes;
/* Retain a small command trail in ordinary RAM. The watchdog can report it
 * if the GPU queue stalls, without reading live engine/allocator pointers. */
static unsigned gpu_trail[32][8],gpu_trail_head,gpu_last_command_bytes;
static void trace_draw(unsigned frame,const void*vertex,const void*index,unsigned count,const void*tex0,const void*tex1,unsigned mode){
    unsigned head=__atomic_load_n(&gpu_trail_head,__ATOMIC_RELAXED),row=head&31;
    unsigned values[8]={head,frame,(unsigned)vertex,(unsigned)index,count,(unsigned)tex0,(unsigned)tex1,mode};
    for(unsigned i=0;i<8;++i)__atomic_store_n(&gpu_trail[row][i],values[i],__ATOMIC_RELAXED);
    __atomic_store_n(&gpu_trail_head,head+1,__ATOMIC_RELEASE);
}
void mp_renderer_stall_report(FILE*file){
    /* Which thread waits on what. BE8 engine words are byte-swapped. */
    extern u32 mp_gx_fifo_state[];extern volatile unsigned mp_translator_site;
    extern unsigned mp_vram_promotions;extern u64 mp_gpu_busy_ticks;extern unsigned mp_gpu_commands;
    u32 f[11];for(unsigned i=0;i<11;++i)f[i]=__builtin_bswap32(__atomic_load_n(&mp_gx_fifo_state[i],__ATOMIC_RELAXED));
    gxCmdQueue_s*q=&C3Di_GetContext()->gxQueue;
    fprintf(file,"Stall state: engine site=%u (1 draw done, 2 FIFO space, 3 frame cap, 4 retrace, 5 disc) translator site=%u (1 idle, 2 GPU begin, 3 GPU end, 4 draw, 5 texture, 6 VRAM copy, 7 framebuffer copy) op=%u\n",
        f[9],mp_translator_site,f[10]);
    fprintf(file,"FIFO produce=%u published=%u consumed=%u stop=%u sleeping=%u/%u frames recorded=%u done=%u delivered=%u\n",
        f[0],f[1],f[2],f[3],f[4],f[5],f[6],f[7],f[8]);
    fprintf(file,"GPU queue entries=%u current=%u completed=%u max=%u; GPU commands=%u busy=%.1f ms; VBlank=%lu retrace clock ok; VRAM promotions=%u\n",
        q->numEntries,q->curEntry,q->lastEntry,q->maxEntries,mp_gpu_commands,mp_gpu_busy_ticks*1000.0/SYSCLOCK_ARM11,(unsigned long)C3D_FrameCounter(0),mp_vram_promotions);
    unsigned end=__atomic_load_n(&gpu_trail_head,__ATOMIC_ACQUIRE),start=end>32?end-32:0;
    fprintf(file,"Last GPU command bytes=%u; recent draws (sequence frame vertex index count tex0 tex1 mode):\n",__atomic_load_n(&gpu_last_command_bytes,__ATOMIC_RELAXED));
    for(unsigned n=start;n<end;++n){unsigned v[8];for(unsigned i=0;i<8;++i)v[i]=__atomic_load_n(&gpu_trail[n&31][i],__ATOMIC_RELAXED);
        fprintf(file,"%u %u %08x %08x %u %08x %08x %u\n",v[0],v[1],v[2],v[3],v[4],v[5],v[6],v[7]);}
}
#ifdef MP_SMOKE_TEST
static volatile unsigned command_byte_budget=COMMAND_BUFFER_BYTES;
#endif
static unsigned command_usage(void){
    u32 size,offset;GPUCMD_GetBuffer(NULL,&size,&offset);
    if(offset>size||size>COMMAND_BUFFER_BYTES/4)mp_native_panic("Invalid GPU command buffer position");
    unsigned used=COMMAND_BUFFER_BYTES-(size-offset)*4;
    __atomic_store_n(&gpu_last_command_bytes,used,__ATOMIC_RELAXED);
    if(used>command_peak_bytes)command_peak_bytes=used;
    return used;
}
/* Every CPU-written GPU resource is flushed at its write site. Keep the old
 * whole-heap flush selectable only for automated comparison. */
#ifdef MP_SMOKE_TEST
static volatile unsigned gpu_full_heap_flush;
static volatile unsigned gpu_vblank_wait;
#ifdef MP_ASYNC_PRESENTATION
volatile unsigned gpu_async_present_disable=1;
static void end_command_frame(u8 flags){
    command_usage();unsigned previous=mp_log_phase(MP_LOG_GPU_END),site=mp_translator_site;mp_translator_site=3;
    if(gpu_async_present_disable||gpu_full_heap_flush)mp_early_queue_finish();
    else mp_early_queue_defer();
    C3D_FrameEnd(gpu_full_heap_flush?flags:flags|GX_CMDLIST_FLUSH);
    mp_log_phase(previous);mp_translator_site=site;
}
#else
static void end_command_frame(u8 flags){command_usage();unsigned previous=mp_log_phase(MP_LOG_GPU_END),site=mp_translator_site;mp_translator_site=3;mp_early_queue_finish();C3D_FrameEnd(gpu_full_heap_flush?flags:flags|GX_CMDLIST_FLUSH);mp_log_phase(previous);mp_translator_site=site;}
#endif
#else
#ifdef MP_ASYNC_PRESENTATION
static void end_command_frame(u8 flags){command_usage();unsigned previous=mp_log_phase(MP_LOG_GPU_END),site=mp_translator_site;mp_translator_site=3;mp_early_queue_defer();C3D_FrameEnd(flags|GX_CMDLIST_FLUSH);mp_log_phase(previous);mp_translator_site=site;}
#else
static void end_command_frame(u8 flags){command_usage();unsigned previous=mp_log_phase(MP_LOG_GPU_END),site=mp_translator_site;mp_translator_site=3;mp_early_queue_finish();C3D_FrameEnd(flags|GX_CMDLIST_FLUSH);mp_log_phase(previous);mp_translator_site=site;}
#endif
#endif
static bool begin_command_frame(u8 flags){
    unsigned previous=mp_log_phase(MP_LOG_GPU_BEGIN);u64 start=svcGetSystemTick();
    unsigned site=mp_translator_site;mp_translator_site=2;
    bool result=C3D_FrameBegin(flags);u64 elapsed=svcGetSystemTick()-start;
    mp_translator_site=site;gpu_wait_ticks+=elapsed;mp_gpu_total_wait_ticks+=elapsed;
#ifdef MP_ASYNC_PRESENTATION
    if(result)mp_early_queue_retire();
#endif
    if(result){gpu_early_queue_sent=0;gpu_stream_queue_offset=0;gpu_stream_queue_full=0;}
#ifdef MP_SMOKE_TEST
    render_bench_gpu_wait+=elapsed;
    if(result&&gpu_queue_pending){render_bench_gpu_ms+=C3D_GetDrawingTime();++render_bench_gpu_queues;}
#endif
    if(result&&gpu_queue_pending){gpu_draw_ms+=C3D_GetDrawingTime();++gpu_queue_samples;gpu_queue_pending=0;
#ifdef MP_GPU_PROBE
        gpu_probe_account(C3D_GetDrawingTime());
#endif
    }
    mp_log_phase(previous);return result;
}
#define C3D_FrameEnd(flags) end_command_frame(flags)
#define C3D_FrameBegin(flags) begin_command_frame(flags)
static void reserve_commands(void);
static void checked_draw_elements(GPU_Primitive_t primitive,int count,int type,const void*data){reserve_commands();mp_native_draw_elements(primitive,count,type,data);}
static void checked_draw_arrays(GPU_Primitive_t primitive,int first,int count){reserve_commands();C3D_DrawArrays(primitive,first,count);}
/* Guard each physical draw, including the multiple passes used to emulate
 * complex alpha comparisons. One GX submission may emit many such draws. */
#define C3D_DrawElements(primitive,count,type,data) checked_draw_elements(primitive,count,type,data)
#define C3D_DrawArrays(primitive,first,count) checked_draw_arrays(primitive,first,count)
static const u16*draw_indices;
typedef struct{unsigned id,frame,bytes,count,index_count;float us,vs;int textured;Vertex*vertices;u16*indices;unsigned matrix_mask;
    float(*uv)[2];u32 uv_key[27];unsigned uv_frame; /* Renderer texgen output (texture_matrix_uv). */
#ifdef MP_SMOKE_TEST
    MPStereoBounds*bounds;
#endif
} NativeGeometry;
#define NATIVE_GEOMETRY_ENTRIES 2048
#ifdef MP_SMOKE_TEST
volatile unsigned mp_native_geometry_budget=4*1024*1024; /* development: less of it evicts more */
#define NATIVE_GEOMETRY_BUDGET mp_native_geometry_budget
#else
#define NATIVE_GEOMETRY_BUDGET (4*1024*1024)
#endif
static NativeGeometry native_geometry[NATIVE_GEOMETRY_ENTRIES];
_Static_assert(NATIVE_GEOMETRY_ENTRIES==MP_CACHE_LRU_SLOTS,"Native geometry LRU size");
static MPCacheLru native_geometry_lru;
static unsigned native_geometry_bytes,native_geometry_hits;
#ifdef MP_SMOKE_TEST
unsigned native_geometry_work[8];
static volatile unsigned native_geometry_linear_scan,native_geometry_lru_validate;
unsigned native_geometry_lru_checks;
static volatile unsigned native_geometry_validate;
unsigned native_geometry_checks;
#define NATIVE_WORK(i,n) (native_geometry_work[i]+=(n))
#else
#define NATIVE_WORK(i,n) ((void)0)
#endif
static int frame_active;
static unsigned render_width=320;
#include "../engine/stereo_config.h"
static unsigned stereo_eye;
#ifdef MP_SMOKE_TEST
static volatile unsigned stereo_order_reference;
unsigned stereo_eye_switches,stereo_pairs,stereo_attribute_writes;
static unsigned stereo_reuse_viewport;
#endif
static float stereo_scale_cache,stereo_bias_cache;
static unsigned stereo_shift_valid;
static void still_eye_shift(float scale,float convergence);
/* Vertex attribute 6: eye scale, -convergence and -pop-out limit. */
static void stereo_shift(float scale,float convergence){
    if(still_active()){still_eye_shift(scale,convergence);return;}
    if(!stereo_shift_valid||scale!=stereo_scale_cache||convergence!=stereo_bias_cache
#ifdef MP_SMOKE_TEST
       ||stereo_order_reference
#endif
    ){
        C3D_FixedAttribSet(6,scale,-convergence,-MP_STEREO_POPOUT_LIMIT,0);
        stereo_scale_cache=scale;stereo_bias_cache=convergence;stereo_shift_valid=1;
#ifdef MP_SMOKE_TEST
        ++stereo_attribute_writes;
#endif
    }
}
static void screen_viewport(unsigned width){render_width=width;stereo_eye=0;
#ifdef MP_SMOKE_TEST
    stereo_reuse_viewport=0;
#endif
    C3D_SetViewport(0,(stereo_active?400:0)+(400-width)/2,240,width);}
static Texture textures[MP_TEXTURE_SLOTS];static unsigned texture_count;
static unsigned texture_uploads,texture_evictions;
#ifdef MP_SMOKE_TEST
static volatile unsigned texture_repack_disable,texture_repack_validate;
unsigned texture_repack_checks;
unsigned texture_repack_format_checks[16],texture_repack_fast_ticks[16],texture_repack_reference_ticks[16];
#endif
static MPTextureIndex texture_index;
#ifdef MP_SMOKE_TEST
static volatile unsigned texture_lookup_disable,texture_lookup_validate;
unsigned texture_lookup_checks;
#endif
static unsigned texture_bytes,texture_barriers;
#ifdef MP_SMOKE_TEST
static volatile unsigned texture_budget=16*1024*1024;
static volatile unsigned texture_slot_budget=MP_TEXTURE_SLOTS;
#define TEXTURE_BUDGET texture_budget
#define TEXTURE_SLOT_BUDGET texture_slot_budget
#else
#define TEXTURE_BUDGET (16*1024*1024)
#define TEXTURE_SLOT_BUDGET MP_TEXTURE_SLOTS
#endif
static unsigned texture_generation=1,frame_number;
/* GPU-resident framebuffer copies. GX samples a texture copy through its
 * main-memory address; here the image stays in VRAM and main memory receives
 * only a tag naming the copy. A CPU store or file load over the image
 * replaces the tag, which retires the slot (copied_frame=0). */
#define EFB_SLOTS 16
typedef struct {Texture texture;C3D_RenderTarget*target;unsigned copied_frame,serial;} EfbTexture;
static EfbTexture efb_textures[EFB_SLOTS];static C3D_Tex efb_capture;
static unsigned efb_gpu_copies,efb_serial,efb_coverage_passes,efb_gpu_fallbacks,efb_depth_copies;
#define EFB_TAG 0x4d504546u
static void efb_tag_write(EfbTexture*e){u32*p=(u32*)e->texture.image;p[0]=EFB_TAG;p[1]=e->serial;p[2]=(u32)(e-efb_textures);p[3]=~e->serial;}
static int efb_tag_valid(const EfbTexture*e){
    const volatile u32*p=(const volatile u32*)e->texture.image;
    return e->copied_frame&&p[0]==EFB_TAG&&p[1]==e->serial&&p[2]==(u32)(e-efb_textures)&&p[3]==~e->serial;
}
unsigned efb_discarded_copies;
unsigned efb_cpu_copies,efb_cpu_output_pixels;
static u64 efb_readback_ticks,efb_conversion_ticks;
extern unsigned mp_native_ticks(void);
static volatile unsigned efb_gpu_disable;
static int gpu_efb_copy(const u32*);
#ifdef MP_SMOKE_TEST
static volatile unsigned efb_verify;
static volatile unsigned efb_rgb565_disable,efb_rgb565_validate;
static volatile unsigned efb_rgb5a3_disable=1,efb_rgb5a3_validate;
static volatile unsigned efb_discard_disable=1;
unsigned efb_rgb5a3_checks,efb_rgb5a3_pixels,efb_rgb5a3_ticks[2];
static unsigned discarded_image,discarded_image_bytes;
static volatile unsigned framebuffer_range_disable,texture_content_validate;
unsigned texture_content_checks,texture_hash_checks,texture_dirty_calls,texture_dirty_invalidated,framebuffer_cpu_calls;
unsigned texture_upload_ticks,texture_upload_max_ticks;
unsigned long long texture_hash_bytes,framebuffer_cpu_pixels;
unsigned efb_rgb565_checks,efb_rgb565_pixels,efb_rgb565_ticks[2];
#endif
static const GPU_TESTFUNC depth_comparisons[]={GPU_NEVER,GPU_GREATER,GPU_EQUAL,GPU_GEQUAL,GPU_LESS,GPU_NOTEQUAL,GPU_LEQUAL,GPU_ALWAYS};
static const GPU_TESTFUNC alpha_comparisons[]={GPU_NEVER,GPU_LESS,GPU_EQUAL,GPU_LEQUAL,GPU_GREATER,GPU_NOTEQUAL,GPU_GEQUAL,GPU_ALWAYS};
static u32*efb_pixels;
static u32 uniform_cache[MP_GPU_UNIFORMS][4];
static u8 uniform_valid[MP_GPU_UNIFORMS];
static u32 material0_cache[4];static int material0_valid;
unsigned shader_shortcut_draws[3],shader_shortcut_vertices[3];
#ifdef MP_SMOKE_TEST
unsigned shader_boolean_checks,shader_boolean_routes[3];
#endif
/* Citro3D marks the complete effect block dirty on each setter, even if its
 * value is unchanged. Retain normal-draw state across adjacent batches.
 * Copies and frame-target changes invalidate it before the next draw. */
enum {STATE_CULL=1,STATE_SCISSOR=2,STATE_TEXENV=4,STATE_DEPTH=8,STATE_BLEND=16,STATE_ALPHA=32};
static struct {unsigned valid,cull,clip[4],texenv,depth,blend,src,dst,alpha,overlay,light;} raster_state;
#ifdef MP_SMOKE_TEST
static volatile unsigned raster_state_disable;
unsigned raster_state_hits,raster_state_updates;
#endif
static void raster_state_invalidate(void){raster_state.valid=0;mp_native_tex_bind_invalidate();}
static int state_needed(unsigned bit,int changed){
    int needed=!(raster_state.valid&bit)||changed;raster_state.valid|=bit;
#ifdef MP_SMOKE_TEST
    if(raster_state_disable)needed=1;
    if(needed)++raster_state_updates;else ++raster_state_hits;
#endif
    return needed;
}
static void raster_alpha(unsigned func,unsigned ref){
    unsigned key=func|(ref<<3);
    if(state_needed(STATE_ALPHA,key!=raster_state.alpha))C3D_AlphaTest(func!=7,alpha_comparisons[func],ref);
    raster_state.alpha=key;
}
#ifdef MP_SMOKE_TEST
extern unsigned mp_gx_profile;
unsigned mp_native_detail_ticks[4],mp_native_detail_count[4];
static unsigned native_detail_sequence[4];
static unsigned native_detail_begin(unsigned phase){return mp_gx_profile&&!(native_detail_sequence[phase]++&15)?mp_native_ticks():0;}
static void native_detail_end(unsigned phase,unsigned start){if(start){mp_native_detail_ticks[phase]+=mp_native_ticks()-start;++mp_native_detail_count[phase];}}
#else
static unsigned native_detail_begin(unsigned phase){(void)phase;return 0;}
static void native_detail_end(unsigned phase,unsigned start){(void)phase;(void)start;}
#endif
#define MAX_VERTICES 16384
#define MAX_INDICES (MAX_VERTICES*3)
static unsigned stream_barriers;
#ifdef MP_SMOKE_TEST
static volatile unsigned stream_vertex_budget=MAX_VERTICES;
#define STREAM_VERTEX_BUDGET stream_vertex_budget
#else
#define STREAM_VERTEX_BUDGET MAX_VERTICES
#endif
static void vertex_attributes(int dual){
    int key=dual|(clamped_program_current<<1);if(layer_attributes==key)return;layer_attributes=key;
    C3D_AttrInfo*a=C3D_GetAttrInfo();AttrInfo_Init(a);AttrInfo_AddLoader(a,0,GPU_FLOAT,4);AttrInfo_AddLoader(a,1,GPU_FLOAT,4);AttrInfo_AddLoader(a,2,GPU_FLOAT,2);AttrInfo_AddLoader(a,3,GPU_FLOAT,4);AttrInfo_AddFixed(a,4);
    if(dual)AttrInfo_AddLoader(a,5,GPU_FLOAT,2);
    if(stereo_active||clamped_program_current){if(!dual)AttrInfo_AddFixed(a,5);AttrInfo_AddFixed(a,6);}
    if(clamped_program_current){AttrInfo_AddFixed(a,7);AttrInfo_AddFixed(a,8);
        /* This SDK shifts an int in AttrInfo_AddFixed. Attribute 8 requires
         * a 64-bit shift; write the complete identity permutation explicitly
         * so v8 cannot alias v0 and overwrite the vertex position. */
        a->permutation=UINT64_C(0x876543210);}
}
static u32 read32(const void*p);
static void clamped_attributes(const MPGPUUniforms*u){
    /* Uniform input is an immutable BE8 snapshot owned by the render worker. */
    const float*source[2]={u->post_scale,u->post_bias};
    for(unsigned i=0;i<2;++i){union{u32 u[4];float f[4];}v;
        for(unsigned j=0;j<4;++j)v.u[j]=read32((const u32*)source[i]+j);
        C3D_FixedAttribSet(7+i,v.f[0],v.f[1],v.f[2],v.f[3]);}
}
static void vertex_pointer(const Vertex*first){vertex_attributes(0);C3D_BufInfo*b=C3D_GetBufInfo();BufInfo_Init(b);BufInfo_Add(b,first,sizeof(Vertex),4,0x3210);}
static void layered_vertex_pointer(const Vertex*first,const float*uv){vertex_attributes(1);C3D_BufInfo*b=C3D_GetBufInfo();BufInfo_Init(b);BufInfo_Add(b,first,sizeof(Vertex),4,0x3210);BufInfo_Add(b,uv,8,1,5);}
/* Attribute 2 (texture coordinate) from a separate stream: the interleaved
 * vertex skips its own coordinate with an 8-byte padding component (0xD). */
static void matrix_vertex_pointer(const Vertex*first,const float*uv){vertex_attributes(0);C3D_BufInfo*b=C3D_GetBufInfo();BufInfo_Init(b);BufInfo_Add(b,first,sizeof(Vertex),4,0x3D10);BufInfo_Add(b,uv,8,1,2);}
static void vertex_base(unsigned first){vertex_pointer(vertices+first);}
#ifdef MP_GPU_PROBE
#include "gpu_probe.h"
static void indexed_draw(unsigned first,unsigned count){
    if(gpu_probe_draw(&count))return;
    C3D_DrawElements((point_program_active==1||point_program_active==3)?GPU_GEOMETRY_PRIM:GPU_TRIANGLES,count,C3D_UNSIGNED_SHORT,draw_indices+first);
    gpu_probe_after_draw();
}
#else
static void indexed_draw(unsigned first,unsigned count){C3D_DrawElements((point_program_active==1||point_program_active==3)?GPU_GEOMETRY_PRIM:GPU_TRIANGLES,count,C3D_UNSIGNED_SHORT,draw_indices+first);}
#endif
static int raster_cull(unsigned mode){
    /* Map the GX API modes to this renderer's native viewport convention.
     * Visible CSS/menu polygons arrive clockwise in native clip space.
     * Passing identically named PICA modes culled those visible faces. The
     * synthetic culling fixture must retain this observed menu winding. */
    if(mode==3)return 0;
    C3D_CullFace(mode==1?GPU_CULL_BACK_CCW:mode==2?GPU_CULL_FRONT_CCW:GPU_CULL_NONE);return 1;
}
static void raster_blend(unsigned packed,unsigned src,unsigned dst){
    if((packed&MP_DRAW_GHOST)==MP_DRAW_GHOST_FADE){
        C3D_BlendingColor(packed&0xff000000u);
        C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_CONSTANT_ALPHA,GPU_ONE_MINUS_CONSTANT_ALPHA,GPU_ZERO,GPU_ONE);return;}
    MPBlendState b=mp_blend_state(packed,src,dst);
    if(b.logical)C3D_ColorLogicOp((GPU_LOGICOP)b.logic);
    else C3D_AlphaBlend((GPU_BLENDEQUATION)b.equation,(GPU_BLENDEQUATION)b.equation,
        (GPU_BLENDFACTOR)b.src,(GPU_BLENDFACTOR)b.dst,(GPU_BLENDFACTOR)b.src_alpha,(GPU_BLENDFACTOR)b.dst_alpha);
}
static void flush_dynamic(void){
    if(vertex_count>flushed_vertices){mp_cache_flush(vertices+flushed_vertices,(vertex_count-flushed_vertices)*sizeof(Vertex));flushed_vertices=vertex_count;}
    if(index_count>flushed_indices){mp_cache_flush(indices+flushed_indices,(index_count-flushed_indices)*sizeof(u16));flushed_indices=index_count;}
}
static void reserve_commands(void){
    unsigned limit=COMMAND_BUFFER_BYTES;
#ifdef MP_SMOKE_TEST
    if(command_byte_budget>=2*COMMAND_HEADROOM&&command_byte_budget<limit)limit=command_byte_budget;
#endif
    if(command_usage()+COMMAND_HEADROOM<=limit)return;
    /* Shader/context uploads and list finalization need spare command words.
     * GPUCMD_AddRawCommands does not bounds-check its memcpy. FrameSplit alone
     * advances within the same allocation; finish the queue to recycle it.
     * Keep the partial framebuffer and all vertex/index allocations intact. */
    flush_dynamic();bool used=target->used;target->used=false;C3D_FrameEnd(0);
    MP_AUDIO_TRACE(2,C3D_FrameBegin(0));target->used=used;++command_barriers;
}
/* Texture-matrix coordinates for this frame, written per draw. */
#define TM_UV_CAPACITY 32768
static float(*tm_uv)[2];static unsigned tm_uv_count;
unsigned texture_matrix_draws,texture_matrix_vertices;
static void reserve_dynamic(unsigned needed_vertices,unsigned needed_indices){
    unsigned limit=STREAM_VERTEX_BUDGET;
    if(!limit||limit>MAX_VERTICES)limit=MAX_VERTICES;
    if(needed_vertices>limit||needed_indices>limit*3)mp_native_panic("Single draw exceeds streaming buffer");
    if(vertex_count+needed_vertices<=limit&&index_count+needed_indices<=limit*3)return;
    /* Complete queued draws before recycling their linear-memory ranges.
     * The render target, material state and cache allocations stay live.
     * This saves about 10.7 MiB versus reserving an entire worst-case frame. */
    flush_dynamic();bool used=target->used;target->used=false;C3D_FrameEnd(0);MP_AUDIO_TRACE(2,C3D_FrameBegin(0));target->used=used;
    vertex_count=index_count=flushed_vertices=flushed_indices=tm_uv_count=0;++stream_barriers;
}
typedef u32 WireWord __attribute__((may_alias));
/* Every 32-bit bridge input is an aligned struct/float word. Make that
 * contract explicit so ARM11 uses LDR+REV rather than four byte loads. */
static u32 read32(const void*p){return __builtin_bswap32(*(const WireWord*)p);}
static u16 read16(const void*p){const u8*b=p;return(b[0]<<8)|b[1];}
static void convert_vertices(Vertex*dest,const Vertex*be,unsigned count,int textured,float us,float vs){
    for(unsigned i=0;i<count;++i){Vertex*v=&dest[i];for(unsigned j=0;j<14;++j)((u32*)v)[j]=read32((const u32*)&be[i]+j);
        if(v->n[3]<0){float x=v->p[0];v->p[0]=v->p[1];v->p[1]=-x;}
        if(textured){v->t[0]*=us;v->t[1]=1.f-v->t[1]*vs;}
    }
}
static void still_forget(const Vertex*vertices); /* still_draw.h */
static void native_geometry_free(NativeGeometry*e){
#ifdef MP_SMOKE_TEST
    if(e->bounds){free(e->bounds);stereo_reuse_bounds_bytes-=sizeof(MPStereoBounds);}
#endif
    if(e->id)mp_cache_lru_remove(&native_geometry_lru,(unsigned)(e-native_geometry)+1);
    if(e->vertices){still_forget(e->vertices);linearFree(e->vertices);native_geometry_bytes-=e->bytes;}memset(e,0,sizeof(*e));
}
/* Engine texgen (gx.c texture_coord) for cached raw attributes, with the same
 * floating-point operation order, followed by this texture's padding scale.
 * CPU-transformed vertices (normal.w<0) already hold their final coordinate. */
static void texgen_compute(float(*out)[2],const Vertex*v,unsigned count,const MPGPUUniforms*u,float us,float vs){
    unsigned mode=read32(&u->texgen_mode),source=MP_TEXGEN_SOURCE(mode),rows=mode&MP_TEXGEN_3X4?3:2,identity=mode&64u;
    float m[3][4],q[3][4];
    for(unsigned k=0;k<12;++k){union{u32 u;float f;}w={read32(&u->texgen_matrix[k/4][k%4])};m[k/4][k%4]=w.f;
        union{u32 u;float f;}x={read32(&u->texgen_post[k/4][k%4])};q[k/4][k%4]=x.f;}
    if(mode==MP_TEXGEN_ENABLED){
        /* Animated texture coordinate (TObj SRT, the common case): a 2x4
         * matrix on (u,v,1), in the general path's operation order. */
        for(unsigned i=0;i<count;++i){const Vertex*x=&v[i];float s=x->t[0],t=x->t[1];
            if(x->n[3]>=0){float u0=s,v0=t;s=m[0][0]*u0+m[0][1]*v0+m[0][2]+m[0][3];t=m[1][0]*u0+m[1][1]*v0+m[1][2]+m[1][3];}
            out[i][0]=s*us;out[i][1]=1.f-t*vs;
        }
        mp_cache_flush(out,count*8);++texture_matrix_draws;texture_matrix_vertices+=count;return;
    }
    for(unsigned i=0;i<count;++i){const Vertex*x=&v[i];float s,t;
        if(x->n[3]<0){s=x->t[0];t=x->t[1];}
        else{float tc[3];
            if(source==0){tc[0]=x->t[0];tc[1]=x->t[1];tc[2]=1;}
            else{const float*a=source==1?x->n:x->p;tc[0]=a[0];tc[1]=a[1];tc[2]=a[2];}
            if(!identity){float r[3]={0,0,1};for(unsigned k=0;k<rows;++k)r[k]=m[k][0]*tc[0]+m[k][1]*tc[1]+m[k][2]*tc[2]+m[k][3];tc[0]=r[0];tc[1]=r[1];tc[2]=r[2];}
            if(!(mode&MP_TEXGEN_3X4))tc[2]=1;
            if(mode&MP_TEXGEN_NORMALIZE){float length=sqrtf(tc[0]*tc[0]+tc[1]*tc[1]+tc[2]*tc[2]);if(length>0)for(unsigned k=0;k<3;++k)tc[k]/=length;}
            if(mode&MP_TEXGEN_POST){float r[3];for(unsigned k=0;k<3;++k)r[k]=q[k][0]*tc[0]+q[k][1]*tc[1]+q[k][2]*tc[2]+q[k][3];tc[0]=r[0];tc[1]=r[1];tc[2]=r[2];}
            if((mode&MP_TEXGEN_3X4)&&tc[2]!=0){tc[0]/=tc[2];tc[1]/=tc[2];}
            s=tc[0];t=tc[1];}
        out[i][0]=s*us;out[i][1]=1.f-t*vs;
    }
    mp_cache_flush(out,count*8);++texture_matrix_draws;texture_matrix_vertices+=count;
}
/* Cached geometry keeps its coordinates between frames while the texgen
 * inputs are unchanged, so only animated matrices cost per-vertex work. A
 * buffer already drawn this frame is never rewritten (the GPU may not have
 * read it yet); such a draw uses the per-frame stream instead. */
unsigned texture_matrix_reuses;
static const float*texture_matrix_uv(NativeGeometry*g,const Vertex*v,unsigned count,const MPGPUUniforms*u,float us,float vs){
    u32 key[27];memcpy(key,u->texgen_matrix,48);memcpy(key+12,u->texgen_post,48);key[24]=u->texgen_mode;memcpy(key+25,&us,4);memcpy(key+26,&vs,4);
    if(g&&g->uv&&!memcmp(g->uv_key,key,sizeof(key))){g->uv_frame=frame_number;++texture_matrix_reuses;return g->uv[0];}
    if(g&&g->uv&&g->uv_frame!=frame_number){
        texgen_compute(g->uv,v,count,u,us,vs);memcpy(g->uv_key,key,sizeof(key));g->uv_frame=frame_number;return g->uv[0];
    }
    if(count>TM_UV_CAPACITY)mp_native_panic("Texture-matrix draw exceeds coordinate stream");
    if(tm_uv_count+count>TM_UV_CAPACITY){
        /* Finish queued draws before reusing coordinate storage. The vertex
         * stream keeps its position: this draw's vertices are already there. */
        flush_dynamic();bool used=target->used;target->used=false;C3D_FrameEnd(0);MP_AUDIO_TRACE(2,C3D_FrameBegin(0));target->used=used;
        tm_uv_count=0;++stream_barriers;
    }
    float(*out)[2]=tm_uv+tm_uv_count;tm_uv_count+=count;
    texgen_compute(out,v,count,u,us,vs);return out[0];
}
static NativeGeometry*native_geometry_oldest(void){
    NativeGeometry*old=native_geometry_lru.head?&native_geometry[native_geometry_lru.head-1]:NULL;
    /* Touches are ordered by first use in a frame. If the oldest allocation
     * is still referenced by this frame, none may be released yet. */
    if(old&&old->frame>=frame_number)old=NULL;
#ifdef MP_SMOKE_TEST
    if(native_geometry_linear_scan||native_geometry_lru_validate){NativeGeometry*linear=NULL;
        for(unsigned i=0;i<NATIVE_GEOMETRY_ENTRIES;++i){NativeGeometry*e=&native_geometry[i];if(e->id&&e->frame<frame_number&&(!linear||e->frame<linear->frame))linear=e;}
        if(native_geometry_lru_validate){
            if((old==NULL)!=(linear==NULL)||(old&&old->frame!=linear->frame))mp_native_panic("Geometry LRU differs from oldest-frame scan");
            ++native_geometry_lru_checks;
        }
        if(native_geometry_linear_scan){NATIVE_WORK(6,NATIVE_GEOMETRY_ENTRIES);return linear;}
    }
#endif
    NATIVE_WORK(6,1);return old;
}
#ifdef MP_SMOKE_TEST
static void native_geometry_check_lru(void){
    unsigned entries=0,bytes=0,index=native_geometry_lru.head,previous=0,frame=0;
    while(index){
        if(index>NATIVE_GEOMETRY_ENTRIES||++entries>NATIVE_GEOMETRY_ENTRIES)mp_native_panic("Invalid geometry LRU chain");
        NativeGeometry*e=&native_geometry[index-1];
        if(!e->id||!e->vertices||native_geometry_lru.previous[index]!=previous||e->frame<frame)mp_native_panic("Invalid geometry LRU ordering");
        previous=index;frame=e->frame;bytes+=e->bytes;index=native_geometry_lru.next[index];
    }
    unsigned live=0;for(unsigned i=0;i<NATIVE_GEOMETRY_ENTRIES;++i){
        if(native_geometry[i].id)++live;
        else if(native_geometry_lru.previous[i+1]||native_geometry_lru.next[i+1])mp_native_panic("Freed geometry remains linked");
    }
    if(live!=entries||bytes!=native_geometry_bytes||native_geometry_lru.tail!=previous)mp_native_panic("Geometry LRU accounting mismatch");
    ++native_geometry_lru_checks;
}
static void native_geometry_check(const NativeGeometry*e,const Vertex*be,const Draw*d){
    /* Check reuse against the current bridge inputs, including texture scale
     * and endian conversion. This catches a stale/wrong cache allocation even
     * when the decoded BE geometry and the list's links are both correct. */
    for(unsigned i=0;i<e->count;++i){Vertex fresh;
        convert_vertices(&fresh,be+i,1,e->textured,e->us,e->vs);
        if(memcmp(&fresh,e->vertices+i,sizeof(fresh)))mp_native_panic("Native cached vertex differs from fresh conversion");
    }
    for(unsigned i=0;i<e->index_count;++i)
        if(e->indices[i]!=read16((const u8*)d->indices+2*i))mp_native_panic("Native cached index differs from bridge input");
    ++native_geometry_checks;
}
#endif
/* A palette contains ten matrices, but most meshes reference only a few.
 * Record the exact rows used by immutable converted vertices once, then
 * leave unused PICA uniforms untouched. CPU-transformed vertices use none. */
static unsigned vertex_matrix_mask(const Vertex*v,unsigned count){
    unsigned mask=0;
    for(unsigned i=0;i<count;++i){float row=v[i].n[3];
        if(row>=0&&row<30)mask|=7u<<(unsigned)row;
    }
    return mask;
}
unsigned palette_rows_sent,palette_rows_skipped;
#ifdef MP_AFFINE_IDENTITY_SHADER
#ifndef MP_SMOKE_TEST
#error Affine identity is a development-only candidate
#endif
#include "affine_identity.h"
volatile unsigned affine_identity_disable;
unsigned affine_identity_draws[2],affine_identity_vertices[2];
static unsigned affine_identity_current;
#endif
#include "uniform_upload.h"
#ifdef MP_UNLIT_AFFINE_SHADER
#ifndef MP_SMOKE_TEST
#error Unlit affine is an isolated development candidate
#endif
#include "affine_identity.h"
volatile unsigned unlit_affine_disable=1;
unsigned unlit_affine_draws[2],unlit_affine_vertices[2];
#endif
#include "lighting_uniforms.h"
#ifdef MP_SMOKE_TEST
#include "stereo_fixed.h"
static int stereo_reuse_eligible(NativeGeometry*g,const Draw*d){
    if(stereo_reuse_disable||lighting_uniform_disable||!stereo_active||!g||!d->gpu||d->points||d->layer||
       d->scissor[0]||d->scissor[1]||d->scissor[2]!=640||d->scissor[3]!=480)return 0;
    const MPGPUUniforms*u=(const void*)d->gpu;
    if(read32(&u->post_transform)||read32(&u->constant_color)||(!read32(&u->value[91][0])&&!read32(&u->value[92][0])))return 0;
    unsigned start=mp_native_ticks();
    if(!g->bounds){
        g->bounds=malloc(sizeof(*g->bounds));if(!g->bounds)return 0;
        stereo_reuse_bounds_bytes+=sizeof(*g->bounds);
        mp_stereo_bounds_build(g->bounds,(const MPGPUVertex*)g->vertices,g->count);
    }
    float matrix[30][4]={{0}},projection[4][4];
    for(unsigned group=0;group<10;++group)if(g->bounds->used&(1u<<group)){
        if(read32(&u->matrix_rows)<group*3+3)return 0;
        for(unsigned k=0;k<12;++k){union{u32 u;float f;}v={read32(&u->value[group*3+k/4][k%4])};matrix[group*3+k/4][k%4]=v.f;}
    }
    for(unsigned k=0;k<16;++k){union{u32 u;float f;}v={read32(&u->value[60+k/4][k%4])};projection[k/4][k%4]=v.f;}
    float scale=d->convergence>0?mp_native_stereo_depth*MP_STEREO_PIXELS_PER_SLIDER/render_width:0;
    int inside=stereo_reuse_bounds_reference?
        mp_stereo_bounds_reference(g->bounds,matrix,projection,scale,-scale*d->convergence,render_width==320?.75f:1.f):
        mp_stereo_bounds_inside(g->bounds,matrix,projection,scale,-scale*d->convergence,render_width==320?.75f:1.f);
    stereo_reuse_check_ticks+=mp_native_ticks()-start;++stereo_reuse_checks;return inside;
}
#endif
static void submit_early_prefix(void){
    if(gpu_early_queue_disable||gpu_stream_queue_full||(gpu_stream_queue_disable&&gpu_early_queue_sent))return;
    unsigned limit=gpu_early_queue_bytes;
    /* Very small thresholds are for GPU fixtures, not a release default. */
    if(limit<256||limit>262144)return;
    unsigned used=command_usage();
    if(used-gpu_stream_queue_offset<limit)return;
    /* Append-only streaming ranges and immutable cached geometry/textures
     * stay pinned to frame_number until the existing frame/barrier fence.
     * The command splitter advances its buffer, never overwriting a prefix. */
    flush_dynamic();
    if(gpu_stream_queue_disable?mp_early_queue_submit():mp_early_queue_append()){
        gpu_early_queue_sent=1;gpu_stream_queue_offset=command_usage();
    }else gpu_stream_queue_full=1;
}
/* Renderer-texgen geometry (texgen) also stores its evaluated coordinates in
 * the same allocation (texture_matrix_uv), keeping one linear block each. */
/* So far: textures converted and geometry made for the GPU. What a frame adds is what made it slow. */
static unsigned native_geometry_made;
void mp_renderer_made(unsigned made[2]){made[0]=texture_uploads;made[1]=native_geometry_made;}
static NativeGeometry*native_geometry_get(const Vertex*be,unsigned count,const Draw*d,int textured,float us,float vs,unsigned texgen){
    NATIVE_WORK(0,1);
    if(!d->geometry_id){NATIVE_WORK(1,count);return NULL;}
    NativeGeometry*set=native_geometry+((d->geometry_id^(d->geometry_id>>8))&255)*8,*slot=NULL;
    for(unsigned i=0;i<8;++i){NativeGeometry*e=&set[i];
        if(e->id==d->geometry_id&&e->count==count&&e->index_count==d->index_count&&e->textured==textured&&e->us==us&&e->vs==vs){
#ifdef MP_SMOKE_TEST
            if(native_geometry_validate)native_geometry_check(e,be,d);
#endif
            if(e->frame!=frame_number){mp_cache_lru_touch(&native_geometry_lru,(unsigned)(e-native_geometry)+1);e->frame=frame_number;}
            ++native_geometry_hits;return e;
        }
        if(!e->id||e->frame<frame_number){if(!slot||!e->id||(slot->id&&e->frame<slot->frame))slot=e;}
    }
    NATIVE_WORK(2,1);
    ++native_geometry_made;
    if(!slot){NATIVE_WORK(4,1);return NULL;}native_geometry_free(slot);
    unsigned uv_offset=(count*sizeof(Vertex)+d->index_count*sizeof(u16)+7)&~7u,bytes=texgen?uv_offset+count*8:uv_offset;
    if(bytes>NATIVE_GEOMETRY_BUDGET)return NULL;
    while(native_geometry_bytes+bytes>NATIVE_GEOMETRY_BUDGET){NativeGeometry*old=native_geometry_oldest();
        if(!old){NATIVE_WORK(4,1);return NULL;}NATIVE_WORK(5,1);native_geometry_free(old);
    }
    Vertex*v=linearAlloc(bytes);if(!v)return NULL;
    u16*ib=(void*)(v+count);const u16*src=(void*)d->indices;
    convert_vertices(v,be,count,textured,us,vs);for(unsigned i=0;i<d->index_count;++i)ib[i]=__builtin_bswap16(src[i]);
    NATIVE_WORK(3,count);
    mp_cache_flush(v,bytes);
    *slot=(NativeGeometry){.id=d->geometry_id,.frame=frame_number,.bytes=bytes,.count=count,.index_count=d->index_count,
        .us=us,.vs=vs,.textured=textured,.vertices=v,.indices=ib,.matrix_mask=vertex_matrix_mask(v,count),
        .uv=texgen?(void*)((u8*)v+uv_offset):NULL};native_geometry_bytes+=bytes;
    mp_cache_lru_touch(&native_geometry_lru,(unsigned)(slot-native_geometry)+1);return slot;
}
static volatile unsigned mp_prepare_missed[16]; /* by slot */
static void renderer_begin(void);static void native_submit(const Vertex*be,unsigned count,const Draw*state);
#include "still_draw.h"
static u32 rgba(unsigned r,unsigned g,unsigned b,unsigned a){return(r<<24)|(g<<16)|(b<<8)|a;}
static u32 rgb565(unsigned v){return mp_rgb565(v);}
static u32 rgb5a3(unsigned v){return mp_rgb5a3(v);}
static unsigned morton(unsigned x,unsigned y){return(x&1)|((y&1)<<1)|((x&2)<<1)|((y&2)<<2)|((x&4)<<2)|((y&4)<<3);}
static const void *texture_input(unsigned address,unsigned bytes){
#ifdef MP_RENDER_WORKER
    return mp_render_worker_texture_source(address,bytes);
#else
    (void)bytes;return (const void*)address;
#endif
}
static u32 palette_color(const Draw*d,unsigned i){if(!d->palette||i>=d->palcount)return 0xffffffff;unsigned v=read16((const u8*)texture_input(d->palette,d->palcount*2)+2*i);return d->palfmt==1?rgb565(v):d->palfmt==2?rgb5a3(v):rgba(v&255,v&255,v&255,v>>8);}
static u32 decode(const Draw*d,unsigned x,unsigned y)
{
    unsigned fmt=d->format;const u8*src=texture_input(d->image,mp_texture_source_bytes(fmt,d->w,d->h));unsigned bw=4,bh=4,bytes=32;
    if(fmt==0||fmt==8){bw=bh=8;}else if(fmt==1||fmt==2||fmt==9){bw=8;bh=4;}else if(fmt==6){bytes=64;}else if(fmt==14){bw=bh=8;}
    unsigned pitch=(d->w+bw-1)/bw;const u8*p=src+((y/bh)*pitch+x/bw)*bytes;
    unsigned ix=x%bw,iy=y%bh,k=iy*bw+ix,v;
    switch(fmt){case 0:v=(p[k/2]>>((k&1)?0:4))&15;v*=17;return rgba(v,v,v,v);
    case 1:v=p[k];return rgba(v,v,v,v);
    case 2:v=p[k];return rgba((v&15)*17,(v&15)*17,(v&15)*17,(v>>4)*17);
    case 3:v=read16(p+2*k);return rgba(v&255,v&255,v&255,v>>8);
    case 4:return rgb565(read16(p+2*k));case 5:return rgb5a3(read16(p+2*k));
    case 6:return rgba(p[2*k+1],p[32+2*k],p[32+2*k+1],p[2*k]);
    case 8:return palette_color(d,(p[k/2]>>((k&1)?0:4))&15);
    case 9:return palette_color(d,p[k]);case 10:return palette_color(d,read16(p+2*k)&0x3fff);
    case 14:{p+=((iy/4)*2+ix/4)*8;u32 c[4];mp_cmpr_palette(p,c);return c[(p[4+iy%4]>>(6-2*(ix%4)))&3];}
    default:{char text[160];snprintf(text,sizeof(text),"Unsupported GX texture format %u at %08x, size %ux%u\n",d->format,d->image,d->w,d->h);mp_native_panic(text);return 0;}}
}
static unsigned texture_bucket(const Texture*t){return mp_texture_bucket(t->image,t->palette,t->format,t->w,t->h);}
/* Mip levels below the base to upload: the GX chain of a mipmapped texture
 * object (stored after the base image), for power-of-two images, down to
 * the PICA's 8x8 minimum level. */
static unsigned draw_levels(const Draw*d){
    unsigned levels=(d->wrap_t>>8)&15;if(!levels||(d->w&(d->w-1))||(d->h&(d->h-1)))return 0;
    unsigned m=d->w<d->h?d->w:d->h,maximum=0;while((m>>(maximum+1))>=8)++maximum;
    return levels<maximum?levels:maximum;
}
static unsigned texture_total_bytes(const C3D_Tex*tex){return C3D_TexCalcTotalSize(tex->size,tex->maxLevel);}
#ifdef MP_BANNER_CAPTURE
#include "banner_capture.h"
#endif
static int texture_matches(const Texture*t,const Draw*d){return !t->retired&&t->image==d->image&&t->palette==d->palette&&t->format==d->format&&t->palfmt==d->palfmt&&t->palcount==d->palcount&&t->w==d->w&&t->h==d->h&&t->levels==draw_levels(d);}
#ifdef MP_SMOKE_TEST
static Texture*texture_lookup_linear(const Draw*d){for(unsigned i=0;i<texture_count;++i)if(texture_matches(&textures[i],d))return &textures[i];return NULL;}
#endif
static Texture*texture_lookup(const Draw*d){
#ifdef MP_SMOKE_TEST
    if(texture_lookup_disable&&!texture_lookup_validate)return texture_lookup_linear(d);
#endif
    unsigned bucket=mp_texture_bucket(d->image,d->palette,d->format,d->w,d->h);Texture*found=NULL;
    for(unsigned link=texture_index.head[bucket];link;link=texture_index.next[link-1]){
        Texture*t=&textures[link-1];if(texture_matches(t,d)){found=t;break;}}
#ifdef MP_SMOKE_TEST
    if(texture_lookup_disable||texture_lookup_validate){
        Texture*linear=texture_lookup_linear(d);
        if(texture_lookup_validate){if(linear!=found)mp_native_panic("Texture index differs from linear lookup");++texture_lookup_checks;}
        if(texture_lookup_disable)return linear;
    }
#endif
    return found;
}
static void texture_remove(unsigned i);
#include "texture_vram.h"
static void texture_remove(unsigned i){
    mp_texture_index_remove(&texture_index,texture_bucket(&textures[i]),i);
    texture_vram_forget(&textures[i]);
    texture_bytes-=texture_total_bytes(&textures[i].tex);C3D_TexDelete(&textures[i].tex);
    if(i!=--texture_count){
        mp_texture_index_remove(&texture_index,texture_bucket(&textures[texture_count]),texture_count);
        textures[i]=textures[texture_count];mp_texture_index_add(&texture_index,texture_bucket(&textures[i]),i);
    }
}
static const Draw*texture_pin;static unsigned texture_pin_bytes;
static int texture_evict(void){
    unsigned oldest=texture_count;
    for(unsigned i=0;i<texture_count;++i)if(textures[i].frame<frame_number&&(!texture_pin||!texture_matches(&textures[i],texture_pin))&&
        (oldest==texture_count||textures[i].frame<textures[oldest].frame))oldest=i;
    if(oldest==texture_count)return 0;texture_remove(oldest);++texture_evictions;return 1;
}
static void texture_barrier(void){
    /* Large scenes may reference more textures than fit at once. Finish the
     * queued draws before evicting their textures, retaining the color buffer
     * and rendering the rest of this game frame into it. */
    flush_dynamic();bool used=target->used;target->used=false;C3D_FrameEnd(0);MP_AUDIO_TRACE(2,C3D_FrameBegin(0));target->used=used;
    for(unsigned i=0;i<texture_count;++i)textures[i].frame=0;++texture_barriers;
}
static void texture_warm_dirty(unsigned changed,unsigned bytes);
static u32 texture_hash(const Draw*d){
    unsigned size=mp_texture_source_bytes(d->format,d->w,d->h);
#ifdef MP_SMOKE_TEST
    ++texture_hash_checks;texture_hash_bytes+=size+(d->palette?d->palcount*2:0);
#endif
    u32 hash=2166136261u;const u32*words=texture_input(d->image,size);
    for(unsigned i=0;i<size/4;++i)hash=(hash^words[i])*16777619u;
    if(d->palette){const u16*p=texture_input(d->palette,d->palcount*2);for(unsigned i=0;i<d->palcount;++i)hash=(hash^p[i])*16777619u;}
    return hash;
}
void mp_native_texture_dirty(unsigned changed,unsigned bytes,unsigned cpu_written){
    if(!bytes)return;
    texture_warm_dirty(changed,bytes);
#ifdef MP_SMOKE_TEST
    if(framebuffer_range_disable)return;
    ++texture_dirty_calls;
#endif
    for(unsigned i=0;i<texture_count;++i){Texture*t=&textures[i];
        if(!t->retired&&t->generation==texture_generation&&mp_texture_source_overlap(t->image,t->source_bytes,t->palette,t->palcount,changed,bytes)){
            t->generation=texture_generation-1;
#ifdef MP_SMOKE_TEST
            ++texture_dirty_invalidated;
#endif
        }
    }
    /* CPU writes can replace a GPU-only image during its frame of use.
     * CPU invalidation is not a write and must retain the completed copy. */
    if(cpu_written)for(unsigned i=0;i<EFB_SLOTS;++i){EfbTexture*e=&efb_textures[i];Texture*t=&e->texture;
        if(e->copied_frame&&mp_texture_source_overlap(t->image,t->source_bytes,0,0,changed,bytes))e->copied_frame=0;
    }
#ifdef MP_SMOKE_TEST
    if(cpu_written&&mp_texture_source_overlap(discarded_image,discarded_image_bytes,0,0,changed,bytes))discarded_image=discarded_image_bytes=0;
#endif
}
static void framebuffer_texture_visibility(const u32*q){
#ifdef MP_SMOKE_TEST
    if(framebuffer_range_disable){++texture_generation;return;}
#endif
    mp_native_texture_dirty(q[0],mp_texture_source_bytes(q[7],q[5],q[6]),0);
}
/* Decode a GX texture into native tiles of the given storage format. */
static void texture_decode_into(void*out,unsigned w,unsigned h,const Draw*d,unsigned format,unsigned source_bytes,unsigned bytes){
    if(d->format==14){mp_cmpr_to_native(out,w,h,texture_input(d->image,source_bytes),d->w,d->h);return;}
    MPTextureSource source={texture_input(d->image,source_bytes),d->palette?texture_input(d->palette,d->palcount*2):NULL,d->w,d->h,d->format,d->palfmt,d->palcount};
    int repacked=0;
#ifdef MP_SMOKE_TEST
    unsigned repack_start=texture_repack_validate?mp_native_ticks():0;
    if(!texture_repack_disable)
#endif
    repacked=mp_texture_repack(out,w,h,&source);
#ifdef MP_SMOKE_TEST
    unsigned repack_ticks=texture_repack_validate?mp_native_ticks()-repack_start:0;
#endif
    if(!repacked)for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x){unsigned tx=x<d->w?x:d->w-1,ty=y<d->h?y:d->h-1;mp_texture_store(out,((y/8)*(w/8)+x/8)*64+morton(x,y),format,decode(d,tx,ty));}
#ifdef MP_SMOKE_TEST
    if(repacked&&texture_repack_validate){
        void*reference=calloc(1,bytes);if(!reference)mp_native_panic("Texture verification allocation failed");
        unsigned reference_start=mp_native_ticks();
        for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x){unsigned tx=x<d->w?x:d->w-1,ty=y<d->h?y:d->h-1;mp_texture_store(reference,((y/8)*(w/8)+x/8)*64+morton(x,y),format,decode(d,tx,ty));}
        unsigned reference_ticks=mp_native_ticks()-reference_start;
        if(memcmp(reference,out,bytes))mp_native_panic("Native texture repack differs from original conversion");
        free(reference);++texture_repack_checks;
        ++texture_repack_format_checks[d->format];texture_repack_fast_ticks[d->format]+=repack_ticks;texture_repack_reference_ticks[d->format]+=reference_ticks;
    }
#else
    (void)bytes;
#endif
}
#include "texture_compact.h"
/* Generated mip chains. The 240-line screen samples textures authored for
 * 480 lines about 2x minified, so neighbouring pixels read texels far apart
 * and miss PICA's texture cache (hardware probe: texture reads were 48 of
 * 65 ms on Green Greens). World and stage-background textures (Draw
 * wrap_t bit 13) without a GX chain get box-filtered levels down to 8x8;
 * PICA then reads the level matching the drawn size. HUD and menu layouts
 * are left alone: their 1-texel strokes fade when averaged.
 * Colour averages are alpha-weighted where alpha is independent, so
 * transparent texels do not darken edges; 1-bit alpha levels threshold at
 * half. The base level is unchanged. */
#ifdef MP_SMOKE_TEST
volatile unsigned mp_texture_mips_disable;
#else
#define mp_texture_mips_disable 0
#endif
unsigned mp_texture_mip_chains,mp_texture_mip_bytes;
static unsigned generated_levels(const Draw*d,unsigned w,unsigned h){
    if(mp_texture_mips_disable||draw_levels(d)||!((d->wrap_t>>13)&1))return 0;
    unsigned m=w<h?w:h,levels=0;while((m>>(levels+1))>=8)++levels;
    return levels;
}
static unsigned texel_index(unsigned w,unsigned x,unsigned y){return ((y/8)*(w/8)+x/8)*64+morton(x,y);}
/* One stored texel as 0xRRGGBBAA (the inverse of mp_texture_store). */
static uint32_t texel_load(const void*data,unsigned index,unsigned format){
    const uint8_t*bytes=data;unsigned r,g,b,a=255;
    if(format==GPU_L4){r=g=b=((bytes[index/2]>>((index&1)*4))&15)*17;}
    else if(format==GPU_L8)r=g=b=bytes[index];
    else if(format==GPU_LA4){r=g=b=(bytes[index]>>4)*17;a=(bytes[index]&15)*17;}
    else if(format==GPU_LA8){unsigned v=((const uint16_t*)data)[index];r=g=b=v>>8;a=v&255;}
    else if(format==GPU_RGB565){unsigned v=((const uint16_t*)data)[index];r=((v>>11)*255+15)/31;g=(((v>>5)&63)*255+31)/63;b=((v&31)*255+15)/31;}
    else if(format==GPU_RGBA5551){unsigned v=((const uint16_t*)data)[index];r=((v>>11)*255+15)/31;g=(((v>>6)&31)*255+15)/31;b=(((v>>1)&31)*255+15)/31;a=(v&1)?255:0;}
    else return ((const uint32_t*)data)[index];
    return (r<<24)|(g<<16)|(b<<8)|a;
}
/* Scratch for texture_generate_levels: two levels, used in turn. */
#define MIP_WORK_TEXELS(w,h) ((w)*(h)/4+(w)*(h)/16)
static uint32_t*texture_mip_scratch(unsigned need){
    static uint32_t*work;static unsigned capacity;
    if(need>capacity){free(work);work=malloc(need*4);capacity=work?need:0;if(!work)mp_native_panic("Mip generation allocation failed");}
    return work;
}
static void texture_generate_levels(C3D_Tex*tex,const uint32_t*base,unsigned w,unsigned h,unsigned levels,unsigned format,unsigned clamp_s,unsigned clamp_t,uint32_t*work){
    unsigned weighted=format==GPU_RGBA8||format==GPU_RGBA5551||format==GPU_LA8||format==GPU_LA4;
    /* Clamped sampling stretches a texture's outermost texels. Decals rely
     * on a transparent border there (Whispy Woods' and Bob-ombs' eyes are
     * quads wider than their image), and GX only ever sampled level 0.
     * Averaging draws the decal into the border of smaller levels, which
     * clamping then smears into bars, so keep such borders transparent. */
    /* Empty means alpha 0, or black for formats without alpha (intensity
     * textures supply alpha in the TEV). Level 0's border value is then
     * zero, so a zero border in the smaller levels is exactly what GX drew. */
    unsigned clear=0,mask=weighted?255u:~255u;
    if(clamp_s){unsigned left=1,right=1;
        for(unsigned y=0;y<h;++y){if(base[texel_index(w,0,y)]&mask)left=0;if(base[texel_index(w,w-1,y)]&mask)right=0;}
        clear|=left|right<<1;}
    if(clamp_t){unsigned bottom=1,top=1;
        for(unsigned x=0;x<w;++x){if(base[texel_index(w,x,0)]&mask)bottom=0;if(base[texel_index(w,x,h-1)]&mask)top=0;}
        clear|=bottom<<2|top<<3;}
    const uint32_t*src=base;unsigned sw=w;
    for(unsigned i=1;i<=levels;++i){
        unsigned dw=w>>i,dh=h>>i;uint32_t*dst=(i&1)?work:work+w*h/4;
        for(unsigned y=0;y<dh;++y)for(unsigned x=0;x<dw;++x){
            uint32_t p[4]={src[texel_index(sw,2*x,2*y)],src[texel_index(sw,2*x+1,2*y)],src[texel_index(sw,2*x,2*y+1)],src[texel_index(sw,2*x+1,2*y+1)]};
            unsigned a=0,c[3]={0,0,0};
            for(unsigned k=0;k<4;++k){unsigned pa=p[k]&255,weight=weighted?pa:1;a+=pa;
                c[0]+=(p[k]>>24)*weight;c[1]+=((p[k]>>16)&255)*weight;c[2]+=((p[k]>>8)&255)*weight;}
            unsigned total=weighted?a:4;uint32_t out;
            if(!total)out=0;
            else{unsigned r=(c[0]+total/2)/total,g=(c[1]+total/2)/total,b=(c[2]+total/2)/total;a=(a+2)/4;
                if(format==GPU_RGBA5551)a=a>=128?255:0;
                out=(r<<24)|(g<<16)|(b<<8)|a;}
            dst[texel_index(dw,x,y)]=out;
        }
        if(clear&1)for(unsigned y=0;y<dh;++y)dst[texel_index(dw,0,y)]=0;
        if(clear&2)for(unsigned y=0;y<dh;++y)dst[texel_index(dw,dw-1,y)]=0;
        if(clear&4)for(unsigned x=0;x<dw;++x)dst[texel_index(dw,x,0)]=0;
        if(clear&8)for(unsigned x=0;x<dw;++x)dst[texel_index(dw,x,dh-1)]=0;
        u32 size;void*level=C3D_Tex2DGetImagePtr(tex,i,&size);unsigned n=dw*dh;
        if(format==GPU_RGBA8||format==GPU_RGB565||format==GPU_RGBA5551)texture_compact_store(level,dst,n,format);
        else{memset(level,0,size);for(unsigned k=0;k<n;++k)mp_texture_store(level,k,format,dst[k]);}
        src=dst;sw=dw;
    }
}
/* Enter the texture allocated in the next free slot into the cache. */
static void texture_register(Texture*t,const Draw*d,unsigned levels,unsigned hash,unsigned source_bytes){
    ++texture_count;++texture_uploads;texture_bytes+=texture_total_bytes(&t->tex);
    t->image=d->image;t->palette=d->palette;t->format=d->format;t->palfmt=d->palfmt;t->palcount=d->palcount;t->w=d->w;t->h=d->h;t->uw=d->w;t->vh=d->h;t->levels=levels;t->hash=hash;t->source_bytes=source_bytes;t->generation=texture_generation;t->frame=frame_number;t->retired=0;
    mp_texture_index_add(&texture_index,texture_bucket(t),texture_count-1);
}
static void texture_filters(Texture*t,const Draw*d,unsigned levels,unsigned generated){
    C3D_TexSetFilter(&t->tex,GPU_LINEAR,GPU_LINEAR);
    if(levels)C3D_TexSetFilterMipmap(&t->tex,(d->wrap_t>>12)&1?GPU_LINEAR:GPU_NEAREST);
    else if(generated)C3D_TexSetFilterMipmap(&t->tex,GPU_NEAREST);
    C3D_TexSetWrap(&t->tex,GPU_CLAMP_TO_EDGE,GPU_CLAMP_TO_EDGE);
}
#include "texture_warm.h"
/* The worker: below every other thread of the engine's core, so it runs only
 * while they sleep. Created with the first request. */
static Thread texture_warm_thread;static LightEvent texture_warm_event;static unsigned texture_warm_stop;
static void texture_warm_signal(void){LightEvent_Signal(&texture_warm_event);}
static void texture_warm_main(void*unused){
    (void)unused;
    for(;;){LightEvent_Wait(&texture_warm_event);if(__atomic_load_n(&texture_warm_stop,__ATOMIC_ACQUIRE))return;texture_warm_work();}
}
/* From the GX stream (big-endian): image, width, height, format, palette,
 * palette format, palette entries, wrap S, wrap T, first of a list. */
void mp_native_texture_warm(const u32*q){
    static unsigned failed;
    if(!texture_warm_thread){
        if(failed)return;
        s32 priority=0x30;svcGetThreadPriority(&priority,CUR_THREAD_HANDLE);
        LightEvent_Init(&texture_warm_event,RESET_ONESHOT);
        texture_warm_thread=threadCreate(texture_warm_main,NULL,16384,priority<0x3e?priority+2:0x3f,-2,false);
        if(!texture_warm_thread){failed=1;mp_native_log("Textures are not prepared ahead: no worker thread\n");return;}
    }
    Draw d={0};d.image=read32(q);d.w=read32(q+1);d.h=read32(q+2);d.format=read32(q+3);d.palette=read32(q+4);
    d.palfmt=read32(q+5);d.palcount=read32(q+6);d.wrap_s=read32(q+7);d.wrap_t=read32(q+8);
    texture_warm_add(&d,read32(q+9));
}
static void texture_warm_exit(void){
    if(!texture_warm_thread)return;
    __atomic_store_n(&texture_warm_stop,1,__ATOMIC_RELEASE);texture_warm_signal();
    threadJoin(texture_warm_thread,U64_MAX);threadFree(texture_warm_thread);texture_warm_thread=NULL;
}
static Texture*texture(const Draw*d)
{
    if(!d->image||!d->w||!d->h)return NULL;
#ifdef MP_SMOKE_TEST
    if(discarded_image&&mp_texture_source_overlap(discarded_image,discarded_image_bytes,0,0,d->image,mp_texture_source_bytes(d->format,d->w,d->h)))
        mp_native_panic("Results scratch copy unexpectedly sampled");
#endif
    for(unsigned i=0;i<EFB_SLOTS;++i){EfbTexture*e=&efb_textures[i];Texture*t=&e->texture;
        if(e->copied_frame&&t->image==d->image&&t->w==d->w&&t->h==d->h&&t->format==d->format){
            if(!efb_tag_valid(e)){e->copied_frame=0;break;}
            t->frame=frame_number;return t;}}
    Texture*cached=texture_lookup(d);if(cached&&cached->generation==texture_generation){
#ifdef MP_SMOKE_TEST
        if(texture_content_validate){++texture_content_checks;if(texture_hash(d)!=cached->hash)mp_native_panic("Texture reused after an untracked source change");}
#endif
        if(cached->frame+1==frame_number)texture_vram_promote(cached);
        cached->frame=frame_number;return cached;
    }
    u32 hash=texture_hash(d);
    if(cached&&cached->hash==hash){cached->generation=texture_generation;cached->frame=frame_number;return cached;}if(cached)cached->retired=1;
#ifdef MP_SMOKE_TEST
    unsigned upload_start=mp_native_ticks();
#endif
    unsigned w=8,h=8;while(w<d->w)w*=2;while(h<d->h)h*=2;
    if(w>1024||h>1024)mp_native_panic("Texture exceeds PICA dimensions");
    unsigned upload_site=mp_translator_site;mp_translator_site=5;
    unsigned format=mp_texture_format(d->format,d->palfmt),source_bytes=mp_texture_source_bytes(d->format,d->w,d->h);
    unsigned levels=draw_levels(d),base_bytes=source_bytes;
    for(unsigned i=1;i<=levels;++i)source_bytes+=mp_texture_source_bytes(d->format,d->w>>i,d->h>>i);
    unsigned generated=generated_levels(d,w,h),chain=levels?levels:generated;
    /* 32-bit decodes that fit a 16-bit format exactly (or, for CMPR's blended
     * entries, within one 5/6-bit step) are stored at half size. */
    const uint32_t*staged=NULL;
    if(format==0&&texture_compact_candidate(d)){
        uint32_t*scratch=texture_compact_scratch(w*h);
        if(scratch){memset(scratch,0,w*h*4);texture_decode_into(scratch,w,h,d,0,base_bytes,w*h*4);
            format=texture_compact_format(scratch,w*h);staged=scratch;}
    }
    unsigned needed=C3D_TexCalcTotalSize(w*h*mp_texture_bits(format)/8,chain);
    /* A debug pressure limit can be smaller than one texture. Permit that
     * one allocation so the pressure test cannot deadlock the eviction loop. */
    unsigned budget=TEXTURE_BUDGET;if(budget<needed+texture_pin_bytes)budget=needed+texture_pin_bytes;
    /* Menus fill the old 256-entry limit at only 2-3 MiB. Retain more small
     * labels/portraits under the same 16 MiB byte cap to avoid redecoding. */
    unsigned slots=TEXTURE_SLOT_BUDGET;if(texture_pin&&slots<2)slots=2;
    while(texture_count>=slots||texture_bytes+needed>budget){if(!texture_evict())texture_barrier();}
    Texture*t=&textures[texture_count];
    while(!C3D_TexInitWithParams(&t->tex,NULL,(C3D_TexInitParams){w,h,chain,(GPU_TEXCOLOR)format,GPU_TEX_2D,false})){
        if(!texture_count)mp_native_panic("Native texture memory exhausted");
        if(!texture_evict())texture_barrier();t=&textures[texture_count];
    }
    texture_register(t,d,levels,hash,source_bytes);
    if(staged)texture_compact_store(t->tex.data,staged,w*h,format);
    else{memset(t->tex.data,0,t->tex.size);texture_decode_into(t->tex.data,w,h,d,format,base_bytes,t->tex.size);}
    /* Lower levels: each GX level follows the previous one in the image. */
    for(unsigned i=1,offset=base_bytes;i<=levels;++i){
        Draw level=*d;level.image=d->image+offset;level.w=d->w>>i;level.h=d->h>>i;
        unsigned bytes=mp_texture_source_bytes(d->format,level.w,level.h),size;offset+=bytes;
        void*out=C3D_Tex2DGetImagePtr(&t->tex,i,&size);unsigned lw=w>>i,lh=h>>i;
        uint32_t*scratch=staged?texture_compact_scratch(lw*lh):NULL;
        if(scratch){memset(scratch,0,lw*lh*4);texture_decode_into(scratch,lw,lh,&level,0,bytes,lw*lh*4);texture_compact_store(out,scratch,lw*lh,format);}
        else{memset(out,0,size);texture_decode_into(out,lw,lh,&level,format,bytes,size);}
    }
    if(generated){
        /* The 32-bit base: the compaction decode, the RGBA8 texture itself,
         * or a fresh 32-bit decode for 4/8/16-bit native formats. */
        const uint32_t*base=staged?staged:format==GPU_RGBA8?(const uint32_t*)t->tex.data:NULL;
        if(!base){uint32_t*scratch=texture_compact_scratch(w*h);if(!scratch)mp_native_panic("Mip base allocation failed");
            for(unsigned k=0;k<w*h;++k)scratch[k]=texel_load(t->tex.data,k,format);base=scratch;}
        texture_generate_levels(&t->tex,base,w,h,generated,format,(d->wrap_s&255)==0,(d->wrap_t&255)==0,texture_mip_scratch(MIP_WORK_TEXELS(w,h)));
        ++mp_texture_mip_chains;mp_texture_mip_bytes+=texture_total_bytes(&t->tex)-t->tex.size;
    }
    texture_filters(t,d,levels,generated);C3D_TexFlush(&t->tex);
    mp_native_tex_bind_invalidate();mp_translator_site=upload_site;
#ifdef MP_SMOKE_TEST
    unsigned upload_ticks=mp_native_ticks()-upload_start;texture_upload_ticks+=upload_ticks;
    if(upload_ticks>texture_upload_max_ticks)texture_upload_max_ticks=upload_ticks;
#endif
    return t;
}
int mp_renderer_init(void)
{
    if(!C3D_Init(COMMAND_BUFFER_BYTES))return 0;
    target=C3D_RenderTargetCreate(240,400,GPU_RB_RGBA8,(C3D_DEPTHTYPE){.__i=GPU_RB_DEPTH24_STENCIL8});if(!target)return 0;
    mono_target=target;
    C3D_RenderTargetSetOutput(target,GFX_TOP,GFX_LEFT,GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8)|GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8));
    dvlb=DVLB_ParseFile((u32*)mp_shader,mp_shader_size);if(!dvlb)return 0;
    shaderProgramInit(&program);shaderProgramSetVsh(&program,&dvlb->DVLE[0]);
    shaderProgramInit(&point_program);shaderProgramSetVsh(&point_program,&dvlb->DVLE[0]);shaderProgramSetGsh(&point_program,&dvlb->DVLE[1],3);
    dual_dvlb=DVLB_ParseFile((u32*)mp_dual_shader,mp_dual_shader_size);if(!dual_dvlb)return 0;
    shaderProgramInit(&dual_program);shaderProgramSetVsh(&dual_program,&dual_dvlb->DVLE[0]);
    stereo_dvlb=DVLB_ParseFile((u32*)mp_stereo_shader,mp_stereo_shader_size);
    stereo_dual_dvlb=DVLB_ParseFile((u32*)mp_dual_stereo_shader,mp_dual_stereo_shader_size);
    DVLB_s*boolean_layouts[]={dvlb,dual_dvlb,stereo_dvlb,stereo_dual_dvlb};
    for(unsigned i=0;i<4;++i){
        if(!boolean_layouts[i])return 0;
        for(unsigned b=0;b<16;++b)
            if(DVLE_GetUniformRegister(&boolean_layouts[i]->DVLE[0],lighting_boolean_names[b])!=0x68+b)
                mp_native_panic("Shader boolean uniform layout changed");
    }
    if(!stereo_dvlb||!stereo_dual_dvlb||!still_init())return 0;
    shaderProgramInit(&stereo_program);shaderProgramSetVsh(&stereo_program,&stereo_dvlb->DVLE[0]);
    shaderProgramInit(&stereo_point_program);shaderProgramSetVsh(&stereo_point_program,&stereo_dvlb->DVLE[0]);shaderProgramSetGsh(&stereo_point_program,&stereo_dvlb->DVLE[1],3);
    shaderProgramInit(&stereo_dual_program);shaderProgramSetVsh(&stereo_dual_program,&stereo_dual_dvlb->DVLE[0]);
    const unsigned char*clamped_data[]={mp_clamped_base,mp_clamped_dual,mp_clamped_stereo,mp_clamped_dual_stereo};
    const unsigned clamped_sizes[]={mp_clamped_base_size,mp_clamped_dual_size,mp_clamped_stereo_size,mp_clamped_dual_stereo_size};
    for(unsigned i=0;i<4;++i){clamped_dvlb[i]=DVLB_ParseFile((u32*)clamped_data[i],clamped_sizes[i]);if(!clamped_dvlb[i])return 0;
        for(unsigned b=0;b<16;++b)if(DVLE_GetUniformRegister(&clamped_dvlb[i]->DVLE[0],lighting_boolean_names[b])!=0x68+b)mp_native_panic("Clamped shader boolean layout changed");}
    for(unsigned i=0;i<6;++i){unsigned j=(i>=3?2:0)+(i%3==2);
        shaderProgramInit(&clamped_program[i]);shaderProgramSetVsh(&clamped_program[i],&clamped_dvlb[j]->DVLE[0]);
        if(i%3==1)shaderProgramSetGsh(&clamped_program[i],&clamped_dvlb[j]->DVLE[1],3);}

#ifdef MP_SMOKE_TEST
    const unsigned char*ref_data[]={mp_light_reference_base,mp_light_reference_dual,mp_light_reference_stereo,mp_light_reference_dual_stereo};
    const unsigned ref_size[]={mp_light_reference_base_size,mp_light_reference_dual_size,mp_light_reference_stereo_size,mp_light_reference_dual_stereo_size};
    for(unsigned i=0;i<4;++i){light_reference_dvlb[i]=DVLB_ParseFile((u32*)ref_data[i],ref_size[i]);if(!light_reference_dvlb[i])return 0;}
    for(unsigned i=0;i<6;++i){unsigned ref=(i>=3?2:0)+(i%3==2);
        shaderProgramInit(&light_reference_program[i]);shaderProgramSetVsh(&light_reference_program[i],&light_reference_dvlb[ref]->DVLE[0]);
        if(i%3==1)shaderProgramSetGsh(&light_reference_program[i],&light_reference_dvlb[ref]->DVLE[1],3);
    }
    stereo_reuse_dvlb=DVLB_ParseFile((u32*)mp_stereo_reuse_shader,mp_stereo_reuse_shader_size);if(!stereo_reuse_dvlb)return 0;
    shaderProgramInit(&stereo_reuse_program);shaderProgramSetVsh(&stereo_reuse_program,&stereo_reuse_dvlb->DVLE[0]);
    shaderProgramSetGsh(&stereo_reuse_program,&stereo_reuse_dvlb->DVLE[1],9);
    if(stereo_dvlb->numDVLE!=3||stereo_dvlb->DVLP.codeSize>=512)mp_native_panic("Shared stereo shader layout changed");
    shaderProgramInit(&stereo_reuse_shared_program);
    shaderProgramSetVsh(&stereo_reuse_shared_program,&stereo_dvlb->DVLE[0]);
    shaderProgramSetGsh(&stereo_reuse_shared_program,&stereo_dvlb->DVLE[2],9);
#endif
#ifdef MP_GPU_PROBE
    gpu_probe_init();
#endif
    /* Reserve the stereo target before VRAM texture promotion fragments VRAM;
     * the slider can be raised at any time. */
    stereo_init();
    vertices=linearAlloc(MAX_VERTICES*sizeof(Vertex));indices=linearAlloc(MAX_INDICES*sizeof(u16));layer_uv=linearAlloc(MAX_VERTICES*8);tm_uv=linearAlloc(TM_UV_CAPACITY*8);return vertices!=NULL&&indices!=NULL&&layer_uv!=NULL&&tm_uv!=NULL;
}
static volatile unsigned hold_frame;static unsigned frame_held;
void mp_native_hold_frame(void){hold_frame=1;}
static void renderer_begin(void)
{
    /* Melee's pad/VI queue already paces simulation at 60 Hz. Waiting for a
     * second VBlank here quantizes a late frame to 30/20/15 FPS. Still wait
     * for the previous GPU queue before recycling any streaming storage. */
    if(frame_active)return;
    frame_pending=0;
    /* The Group list's Mii heads (mii_icon.c), outside the frame: free what the GPU is done with, copy a finished icon
     * back, start the next head. */
    {extern void mp_mii_icon_between(void);mp_mii_icon_between();}
#ifdef MP_BANNER_CAPTURE
    banner_capture_begin();
#endif
#ifdef MP_SMOKE_TEST
    MP_AUDIO_TRACE(2,C3D_FrameBegin(gpu_vblank_wait?C3D_FRAME_SYNCDRAW:0));
#else
    MP_AUDIO_TRACE(2,C3D_FrameBegin(0));
#endif
    /* The GPU has finished everything up to here: whole frames (frame_work.h). */
    {extern u32 mp_gpu_busy_us(void);mp_gpu_frames_us=mp_gpu_busy_us();}
    frame_active=1;++frame_number;
#ifdef MP_GPU_PROBE
    gpu_probe_frame_begin();
#endif
    /* One step of a Mii head (mii_icon.c), drawn into this frame before anything of ours, with no waits. Then nothing
     * it left behind may survive into the rest of the frame: its fragment lighting and stencil, and the uniform values
     * this renderer believes are installed (its shader wrote the same registers). The rest (program, attributes,
     * buffers, texture units and combiners, raster state, target, viewport) is set again below. */
    {extern int mp_mii_icon_step(void);
     if(mp_mii_icon_step()){
        C3D_LightEnvBind(NULL);C3D_StencilTest(false,GPU_ALWAYS,0,255,255);
        C3D_StencilOp(GPU_STENCIL_KEEP,GPU_STENCIL_KEEP,GPU_STENCIL_KEEP);C3D_AlphaTest(false,GPU_ALWAYS,0);
        C3D_SetScissor(GPU_SCISSOR_DISABLE,0,0,0,0);
        memset(uniform_valid,0,sizeof(uniform_valid));material0_valid=0;stereo_shift_valid=0;
        point_program_active=-1;
     }}
    unsigned requested=mp_native_stereo_depth&&stereo_init();
    if(requested!=stereo_active){
        stereo_active=requested;gfxSet3D(stereo_active!=0);
        if(stereo_active){C3D_RenderTargetSetOutput(eye_output[0],GFX_TOP,GFX_LEFT,OUTPUT_FLAGS);C3D_RenderTargetSetOutput(eye_output[1],GFX_TOP,GFX_RIGHT,OUTPUT_FLAGS);}
        else C3D_RenderTargetSetOutput(mono_target,GFX_TOP,GFX_LEFT,OUTPUT_FLAGS);
    }
    target=stereo_active?stereo_target:mono_target;
    /* The held frame is over: show frames again (mp_native_hold_frame). */
    {extern unsigned mp_native_shot_hidden(void);
     if(frame_held){frame_held=0;
        if(!stereo_active)C3D_RenderTargetSetOutput(mono_target,GFX_TOP,GFX_LEFT,OUTPUT_FLAGS);
        else if(!mp_native_shot_hidden()){C3D_RenderTargetSetOutput(eye_output[0],GFX_TOP,GFX_LEFT,OUTPUT_FLAGS);C3D_RenderTargetSetOutput(eye_output[1],GFX_TOP,GFX_RIGHT,OUTPUT_FLAGS);}}}
    /* A pause picture with the slider down draws both eyes but keeps the
     * last frame on screen, which would otherwise jump to the left eye
     * (pause_shot.c). Shown again once 3D stays on without it (slider up). */
    {extern unsigned mp_native_shot_hidden(void);static unsigned hidden,shown;
     if(!stereo_active)hidden=0;
     else if(mp_native_shot_hidden()){shown=0;
        if(!hidden){hidden=1;C3D_RenderTargetDetachOutput(eye_output[0]);C3D_RenderTargetDetachOutput(eye_output[1]);gfxSet3D(false);}}
     else if(hidden&&++shown>=3){hidden=0;gfxSet3D(true);
        C3D_RenderTargetSetOutput(eye_output[0],GFX_TOP,GFX_LEFT,OUTPUT_FLAGS);C3D_RenderTargetSetOutput(eye_output[1],GFX_TOP,GFX_RIGHT,OUTPUT_FLAGS);}}
    if(stereo_active){stereo_shift_valid=0;stereo_shift(0,0);}
    /* Context bindings outlive a GPU frame. Drop them before compacting or
     * freeing cache objects, including when the next draw is untextured. */
    C3D_TexBind(0,NULL);C3D_TexBind(1,NULL);C3D_TexBind(2,NULL);
    texture_vram_frame_begin();still_frame_begin();
    /* Retain unchanged textures across menu visits. Capacity and allocation
     * pressure already evict the least recently used entries; expiring them
     * after 120 frames forced needless decoding when backing out of menus.
     * Reused source addresses are still hash-checked after GX invalidation. */
    for(unsigned i=0;i<texture_count;){if(textures[i].retired)texture_remove(i);else ++i;}
    C3D_RenderTargetClear(target,C3D_CLEAR_ALL,0x000000ff,0);C3D_FrameDrawOn(target);screen_viewport(320);
    raster_state_invalidate();
    clamped_program_current=0;point_program_active=-1;bind_program(0);layer_attributes=-1;vertex_attributes(0);
    vertex_base(0);
    for(int i=0;i<6;++i)C3D_TexEnvInit(C3D_GetTexEnv(i));
    C3D_CullFace(GPU_CULL_NONE);vertex_count=index_count=draw_count=render_vertex_count=flushed_vertices=flushed_indices=tm_uv_count=0;
}
void mp_renderer_begin(void){
    frame_pending=1;
#ifdef MP_SMOKE_TEST
    if(gpu_pipeline_disable)renderer_begin();
#endif
}
static unsigned draw_with_alpha(const Draw*d,unsigned first,unsigned count){
    static struct{unsigned key,func,ref;int simple,used;}cache[64];
    unsigned slot=(d->alpha^(d->alpha>>8)^(d->alpha>>16))&63;
    if(!cache[slot].used||cache[slot].key!=d->alpha){cache[slot].key=d->alpha;cache[slot].used=1;cache[slot].simple=mp_alpha_reduce(d->alpha,&cache[slot].func,&cache[slot].ref);}
    if(cache[slot].simple){
        raster_alpha(cache[slot].func,cache[slot].ref);
        indexed_draw(first,count);return 1;
    }
    unsigned primitive_size=d->points?1:3;
    raster_state.valid&=~STATE_ALPHA;
    if(count>primitive_size){unsigned n=0;for(unsigned i=0;i<count;i+=primitive_size)n+=draw_with_alpha(d,first+i,primitive_size);return n;}
    /* A complex two-comparison predicate uses the otherwise-unused stencil
     * plane. Build A's coverage, then render the B predicate for A=0 and A=1.
     * Preliminary passes never change color or depth. */
    unsigned a=d->alpha&7,ra=(d->alpha>>3)&255,op=(d->alpha>>11)&3,b=(d->alpha>>13)&7,rb=(d->alpha>>16)&255,n=2;
    C3D_DepthTest(false,GPU_ALWAYS,0);C3D_AlphaTest(false,GPU_ALWAYS,0);
    C3D_StencilTest(true,GPU_ALWAYS,0,1,1);C3D_StencilOp(GPU_STENCIL_KEEP,GPU_STENCIL_KEEP,GPU_STENCIL_REPLACE);
    indexed_draw(first,count);
    C3D_StencilTest(true,GPU_ALWAYS,1,1,1);C3D_AlphaTest(a!=7,alpha_comparisons[a],ra);indexed_draw(first,count);
    C3D_DepthTest(d->depth,depth_comparisons[d->func&7],d->color_mask|(d->write?GPU_WRITE_DEPTH:0));
    C3D_StencilOp(GPU_STENCIL_KEEP,GPU_STENCIL_KEEP,GPU_STENCIL_KEEP);
    for(unsigned value=0;value<2;++value){
        unsigned f=op==0?(value?b:0):op==1?(value?7:b):op==2?(value?7-b:b):(value?b:7-b);
        if(!f)continue;C3D_StencilTest(true,GPU_EQUAL,value,1,0);C3D_AlphaTest(f!=7,alpha_comparisons[f],rb);
        indexed_draw(first,count);++n;
    }
    C3D_StencilTest(false,GPU_ALWAYS,0,255,255);return n;
}
static void native_submit(const Vertex*be,unsigned count,const Draw*state);
u64 mp_prepare_ticks; /* spent on draws that only fill the caches */
/* Checking models that should be cached may take this long in a frame. */
#define PREPARE_CHECK_TICKS (8*(SYSCLOCK_ARM11/1000))
unsigned mp_native_prepare_missed(unsigned slot){return mp_prepare_missed[slot&15];}
u64 mp_check_ticks;
/* Checks whose draws are through. */
static volatile unsigned checks_done;
unsigned mp_native_checks_done(void){return checks_done;}
void mp_native_check_done(void){checks_done=checks_done+1;}
void mp_native_submit(const Vertex*be,unsigned count,const Draw*state)
{
    unsigned site=mp_translator_site;mp_translator_site=4;
    unsigned prepare=(read32(&state->blend)&MP_DRAW_GHOST)==MP_DRAW_GHOST_PREPARE;
    if(prepare){
        static unsigned frame;static u64 before;
        unsigned check=read32(&state->blend)&MP_DRAW_GHOST_CHECK;
        u64 start=svcGetSystemTick();
        renderer_begin();still_take_ticks=0;
        if(frame!=frame_number){frame=frame_number;before=mp_check_ticks;}
        if(check&&mp_check_ticks-before>PREPARE_CHECK_TICKS)++mp_prepare_missed[read32(&state->blend)>>MP_DRAW_GHOST_CHECK_SLOT&15];
        else native_submit(be,count,state);
        /* Taking a model down says nothing about what is cached. */
        start+=still_take_ticks;
        *(check?&mp_check_ticks:&mp_prepare_ticks)+=svcGetSystemTick()-start;
    }else native_submit(be,count,state);
    mp_translator_site=site;
}
static void native_submit(const Vertex*be,unsigned count,const Draw*state)
{
    renderer_begin();
    Draw d;for(unsigned i=0;i<sizeof(d)/4;++i)((u32*)&d)[i]=read32((const u32*)state+i);
    clamped_program_current=d.gpu&&read32(&((const MPGPUUniforms*)d.gpu)->post_transform);
    if(clamped_program_current){++clamped_native_draws;clamped_native_vertices+=count;}
    unsigned left_only=(d.blend&MP_DRAW_LEFT_CAPTURE)&&!results_capture_disable;
    d.blend&=~MP_DRAW_LEFT_CAPTURE;
    unsigned ghost=d.blend&MP_DRAW_GHOST;
    if(ghost==MP_DRAW_GHOST_FADE){d.write=0;d.func=3;d.color_mask&=7;} /* less or equal: the depth drawn before it */
    else if(ghost){d.blend=0;d.color_mask=0;}
#ifdef MP_BANNER_CAPTURE
    banner_capture_draw(be,count,&d);
#endif
    if(d.points&&!d.point_size)return;
    if(d.cull==3)return;
    unsigned width=d.screen_width==320?320:400;
    if(render_width!=width)screen_viewport(width);
    /* The zig-zag stereo order can leave the right eye active. An offscreen
     * capture must always populate the left eye read by framebuffer copies. */
    if(left_only&&stereo_active&&stereo_eye)screen_viewport(width);
    unsigned clip[4];if(!mp_scissor_rect_width(d.scissor[0],d.scissor[1],d.scissor[2],d.scissor[3],width,clip)){if(still_taking)still_refuse(2);return;}
    /* PICA's viewport origin is at the bottom; the first VRAM tile rows
     * become the upper half of the 800-pixel framebuffer (left LCD view). */
    if(stereo_active&&!stereo_eye){clip[1]+=400;clip[3]+=400;}
    if(state_needed(STATE_CULL,d.cull!=raster_state.cull))raster_cull(d.cull);
    raster_state.cull=d.cull;
    unsigned measured=native_detail_begin(0);MPTextureLayer layer={0};Texture*t1=NULL;Draw second={0};
    if(d.layer)for(unsigned i=0;i<sizeof(layer)/4;++i)((u32*)&layer)[i]=read32((const u32*)d.layer+i);
    int two_uv=d.layer&&!mp_fragment_one_texture(layer.mode);
    if(two_uv){
        memcpy(&second,&layer,7*4);second.wrap_s=layer.wrap_s;second.wrap_t=layer.wrap_t;
        /* A stage's decal is minified like the texture under it (bit 13:
         * generated mip chain, see generated_levels). */
        if(layer.mode==MP_FRAGMENT_RASTER_DECAL)second.wrap_t|=d.wrap_t&(1u<<13);
        t1=texture(&second);if(!t1)mp_native_panic("Layered material has no second texture");
        /* Eviction compacts the slot array. Pin by key and look up again after
         * the first texture loads, so a cached object pointer cannot go stale. */
        texture_pin=&second;texture_pin_bytes=texture_total_bytes(&t1->tex); /* with its mip levels */
    }
    Texture*t=texture(&d);
    if(two_uv){t1=texture(&second);texture_pin=NULL;texture_pin_bytes=0;if(!t)mp_native_panic("Layered material has no base texture");}
    native_detail_end(0,measured);
#ifndef MP_SMOKE_TEST
    bind_program(still_draw?STILL_PROGRAM:two_uv?2:d.points!=0);
#endif
    if(state_needed(STATE_SCISSOR,memcmp(clip,raster_state.clip,sizeof(clip))!=0))C3D_SetScissor(GPU_SCISSOR_NORMAL,clip[0],clip[1],clip[2],clip[3]);
    memcpy(raster_state.clip,clip,sizeof(clip));
    float us=t?(float)t->uw/t->tex.width:1,vs=t?(float)t->vh/t->tex.height:1;
    if(d.points){
        static const float offsets[]={0,1.f/16,1.f/8,1.f/4,1.f/2,1};
        float uv=d.point_offset<6?offsets[d.point_offset]:0;
        C3D_FVUnifSet(GPU_GEOMETRY_SHADER,0,d.point_size/2880.f,d.point_size/(12.f*width),uv*us,uv*vs);
    }
    measured=native_detail_begin(2);
    /* Renderer texgen reads raw coordinates: convert without the padding scale. */
    unsigned texgen=!two_uv&&d.gpu&&read32(&((const MPGPUUniforms*)d.gpu)->texgen_mode);
    NativeGeometry*geometry=two_uv||still_draw?NULL:native_geometry_get(be,count,&d,t!=NULL&&!texgen,us,vs,texgen);const Vertex*submitted;float*submitted_uv=NULL;
    if(still_draw){submitted=NULL;draw_indices=still_draw->index;}
    else if(geometry){submitted=geometry->vertices;draw_indices=geometry->indices;}
    else{
        NATIVE_WORK(7,count);
        reserve_dynamic(count,d.index_count);
        const u16*src=(void*)d.indices;for(unsigned i=0;i<d.index_count;++i)indices[index_count+i]=__builtin_bswap16(src[i]);
        convert_vertices(vertices+vertex_count,be,count,t!=NULL&&!texgen,us,vs);submitted=vertices+vertex_count;draw_indices=indices+index_count;
        if(two_uv){const u32*source=(const void*)layer.uv;float su=(float)t1->uw/t1->tex.width,sv=(float)t1->vh/t1->tex.height;
            submitted_uv=layer_uv[vertex_count];for(unsigned i=0;i<count;++i){union{u32 u[2];float f[2];}uv={{read32(source+2*i),read32(source+2*i+1)}};
                submitted_uv[2*i]=uv.f[0]*su;submitted_uv[2*i+1]=1.f-uv.f[1]*sv;}
            mp_cache_flush(submitted_uv,count*8);
        }
        vertex_count+=count;index_count+=d.index_count;
    }
    native_detail_end(2,measured);
    if(still_taking)still_take(&d,(const u32*)state,submitted,geometry!=NULL,count,two_uv,texgen,us,vs);
    if(ghost==MP_DRAW_GHOST_PREPARE)return; /* it is in the caches now */
    int reuse=0;
#ifdef MP_SMOKE_TEST
    reuse=!left_only&&stereo_reuse_eligible(geometry,&d);
    bind_program(reuse?3:still_draw?STILL_PROGRAM:two_uv?2:d.points!=0);
#endif
    measured=native_detail_begin(1);
    if(still_draw)still_bind();else{
    unsigned branch=0;
    if(d.gpu){const MPGPUUniforms*u=(const void*)d.gpu;
        branch=(read32(&u->constant_color)?1:0)|((read32(&u->value[MP_GPU_CONFIG][0])||read32(&u->value[MP_GPU_CONFIG+1][0]))?2:0);
    }
#ifdef MP_SMOKE_TEST
    if(shader_shortcuts_disable)branch=2;
#endif
    /* Citro3D accepts shader uniform locations, not bool register indices:
     * b0/b1 are locations 0x68/0x69. Passing 0/1 makes its BIT(id-0x68)
     * shift undefined and can leave both shortcuts permanently disabled. */
    unsigned mask=(branch&1)|((!(branch&2))<<1);
#if defined(MP_SMOKE_TEST) && !defined(MP_AFFINE_IDENTITY_SHADER)
    if(!lighting_uniform_disable||clamped_program_current)
#endif
    if(d.gpu&&!(branch&1)&&(branch&2)){
        mask|=lighting_uniform_mask((const void*)d.gpu);
        unit_attenuation_vertices+=unit_attenuation_current*count;
    }
#ifdef MP_UNLIT_AFFINE_SHADER
    if(d.gpu&&!branch){
        unsigned identity=!lighting_uniform_disable&&!unlit_affine_disable&&mp_affine_identity((const void*)d.gpu);
        mask|=identity<<2;++unlit_affine_draws[identity];unlit_affine_vertices[identity]+=count;
    }
#endif
    unsigned changed=(C3D_BoolUnifs[GPU_VERTEX_SHADER]^mask)&0xffff;
    while(changed){unsigned bit=__builtin_ctz(changed);changed&=changed-1;
        C3D_BoolUnifSet(GPU_VERTEX_SHADER,0x68+bit,!!(mask&(1u<<bit)));}
    unsigned route=(branch&1)?0:(branch&2)?2:1;++shader_shortcut_draws[route];shader_shortcut_vertices[route]+=count;
#ifdef MP_SMOKE_TEST
    unsigned actual=C3D_BoolUnifs[GPU_VERTEX_SHADER]&3,expected=(branch&1)|((!(branch&2))<<1);
    if(actual!=expected)mp_native_panic("Shader boolean uniform location mismatch");
    ++shader_boolean_checks;++shader_boolean_routes[(actual&1)?0:(actual&2)?1:2];
    if((C3D_BoolUnifs[GPU_VERTEX_SHADER]&0xffff)!=mask)mp_native_panic("Lighting boolean uniform mismatch");
    ++lighting_uniform_checks;++lighting_uniform_draws[!!lighting_uniform_disable];
#endif
    if(d.gpu){
#ifdef MP_AFFINE_IDENTITY_SHADER
    affine_identity_current=!lighting_uniform_disable&&!affine_identity_disable&&!(branch&1)&&mp_affine_identity((const void*)d.gpu);
    ++affine_identity_draws[affine_identity_current];affine_identity_vertices[affine_identity_current]+=count;
#endif
    unsigned matrix_mask=geometry?geometry->matrix_mask:vertex_matrix_mask(submitted,count);
#ifdef MP_SMOKE_TEST
    if(palette_upload_disable)matrix_mask=0x3fffffff;
#endif
    upload_gpu_uniforms((const void*)d.gpu,matrix_mask,branch);
    if(clamped_program_current)clamped_attributes((const void*)d.gpu);
    }
    }
    native_detail_end(1,measured);
    measured=native_detail_begin(3);
    const float*matrix_uv=texgen?texture_matrix_uv(geometry,submitted,count,(const void*)d.gpu,us,vs):NULL;
    if(still_draw){}else if(two_uv)layered_vertex_pointer(submitted,submitted_uv);else if(matrix_uv)matrix_vertex_pointer(submitted,matrix_uv);else vertex_pointer(submitted);
    static unsigned sampled;
    if(!still_draw&&sampled++<5){char text[200];const Vertex*v=submitted;snprintf(text,sizeof(text),"GX draw texture=%08lx fmt=%lu %lux%lu rgba=%.2f %.2f %.2f %.2f uv=%.2f %.2f\n",(unsigned long)d.image,(unsigned long)d.format,(unsigned long)d.w,(unsigned long)d.h,v->c[0],v->c[1],v->c[2],v->c[3],v->t[0],v->t[1]);mp_native_log(text);}
    unsigned env_key=d.layer?8:t?!!d.texture_rgb|(!!d.texture_alpha<<1)|((!!d.texture_alpha&&(d.format==0||d.format==1))<<2):0;
    if(!d.layer)env_key|=(d.overlay?16:0)|(d.light?32:0);
    if(d.layer&&layer.mode==MP_FRAGMENT_DECAL){
        /* 0: base texture x constant. 1: mix(previous, label, label alpha).
         * I4/I8 have no alpha channel here; GX reads their intensity. */
        for(unsigned i=0;i<3;++i)C3D_TexEnvInit(C3D_GetTexEnv(i));
        C3D_TexEnv*env=C3D_GetTexEnv(0);
        GPU_TEVOP_A base_alpha=d.format==0||d.format==1?GPU_TEVOP_A_SRC_R:GPU_TEVOP_A_SRC_ALPHA;
        C3D_TexEnvSrc(env,C3D_Both,GPU_TEXTURE0,GPU_CONSTANT,0);C3D_TexEnvFunc(env,C3D_Both,GPU_MODULATE);
        C3D_TexEnvOpAlpha(env,base_alpha,GPU_TEVOP_A_SRC_ALPHA,0);C3D_TexEnvColor(env,layer.tint);
        env=C3D_GetTexEnv(1);
        int intensity=layer.format==0||layer.format==1;
        GPU_TEVOP_A label_alpha=intensity?GPU_TEVOP_A_SRC_R:GPU_TEVOP_A_SRC_ALPHA;
        C3D_TexEnvSrc(env,C3D_Both,GPU_TEXTURE1,GPU_PREVIOUS,GPU_TEXTURE1);C3D_TexEnvFunc(env,C3D_Both,GPU_INTERPOLATE);
        C3D_TexEnvOpRgb(env,GPU_TEVOP_RGB_SRC_COLOR,GPU_TEVOP_RGB_SRC_COLOR,intensity?GPU_TEVOP_RGB_SRC_R:GPU_TEVOP_RGB_SRC_ALPHA);
        C3D_TexEnvOpAlpha(env,label_alpha,GPU_TEVOP_A_SRC_ALPHA,label_alpha);
        raster_state.valid|=STATE_TEXENV;
#ifdef MP_SMOKE_TEST
        ++decal_draws;
#endif
    }else if(d.layer&&layer.mode==MP_FRAGMENT_RASTER_DECAL){
        /* 0: base texture x raster; alpha is the raster's. 1: rgb
         * mix(previous, decal, decal alpha), with I4/I8 as above. */
        for(unsigned i=0;i<3;++i)C3D_TexEnvInit(C3D_GetTexEnv(i));
        C3D_TexEnv*env=C3D_GetTexEnv(0);
        C3D_TexEnvSrc(env,C3D_RGB,GPU_TEXTURE0,GPU_PRIMARY_COLOR,0);C3D_TexEnvFunc(env,C3D_RGB,GPU_MODULATE);
        C3D_TexEnvSrc(env,C3D_Alpha,GPU_PRIMARY_COLOR,0,0);C3D_TexEnvFunc(env,C3D_Alpha,GPU_REPLACE);
        env=C3D_GetTexEnv(1);
        C3D_TexEnvSrc(env,C3D_RGB,GPU_TEXTURE1,GPU_PREVIOUS,GPU_TEXTURE1);C3D_TexEnvFunc(env,C3D_RGB,GPU_INTERPOLATE);
        C3D_TexEnvOpRgb(env,GPU_TEVOP_RGB_SRC_COLOR,GPU_TEVOP_RGB_SRC_COLOR,layer.format==0||layer.format==1?GPU_TEVOP_RGB_SRC_R:GPU_TEVOP_RGB_SRC_ALPHA);
        C3D_TexEnvSrc(env,C3D_Alpha,GPU_PREVIOUS,0,0);C3D_TexEnvFunc(env,C3D_Alpha,GPU_REPLACE);
        raster_state.valid|=STATE_TEXENV;
#ifdef MP_SMOKE_TEST
        ++raster_decal_draws;
#endif
    }else if(d.layer&&layer.mode==MP_FRAGMENT_MASK){
        /* 0: texture x constant; alpha 2 x mix(primary, constant, texture
         * alpha), clamped. 1: alpha x the material alpha. */
        for(unsigned i=0;i<3;++i)C3D_TexEnvInit(C3D_GetTexEnv(i));
        C3D_TexEnv*env=C3D_GetTexEnv(0);
        GPU_TEVOP_A mask_alpha=d.format==0||d.format==1?GPU_TEVOP_A_SRC_R:GPU_TEVOP_A_SRC_ALPHA;
        C3D_TexEnvSrc(env,C3D_RGB,GPU_TEXTURE0,GPU_CONSTANT,0);C3D_TexEnvFunc(env,C3D_RGB,GPU_MODULATE);
        C3D_TexEnvSrc(env,C3D_Alpha,GPU_CONSTANT,GPU_PRIMARY_COLOR,GPU_TEXTURE0);C3D_TexEnvFunc(env,C3D_Alpha,GPU_INTERPOLATE);
        C3D_TexEnvOpAlpha(env,GPU_TEVOP_A_SRC_ALPHA,GPU_TEVOP_A_SRC_ALPHA,mask_alpha);C3D_TexEnvColor(env,layer.tint);
        C3D_TexEnvScale(env,C3D_Alpha,GPU_TEVSCALE_2);
        env=C3D_GetTexEnv(1);
        C3D_TexEnvSrc(env,C3D_RGB,GPU_PREVIOUS,0,0);C3D_TexEnvFunc(env,C3D_RGB,GPU_REPLACE);
        C3D_TexEnvSrc(env,C3D_Alpha,GPU_PREVIOUS,GPU_CONSTANT,0);C3D_TexEnvFunc(env,C3D_Alpha,GPU_MODULATE);
        C3D_TexEnvColor(env,layer.alpha<<24);
        raster_state.valid|=STATE_TEXENV;
#ifdef MP_SMOKE_TEST
        ++mask_draws;
#endif
    }else if(d.layer&&layer.mode){
        for(unsigned i=0;i<3;++i)C3D_TexEnvInit(C3D_GetTexEnv(i));
        C3D_TexEnv*env=C3D_GetTexEnv(0);
        GPU_TEVSRC texture_source=two_uv?GPU_TEXTURE1:GPU_TEXTURE0;
        unsigned fmt=two_uv?layer.format:d.format;
        GPU_TEVOP_A alpha_source=fmt==0||fmt==1?GPU_TEVOP_A_SRC_R:GPU_TEVOP_A_SRC_ALPHA;
        C3D_TexEnvSrc(env,C3D_Both,GPU_CONSTANT,GPU_PRIMARY_COLOR,texture_source);C3D_TexEnvFunc(env,C3D_Both,GPU_INTERPOLATE);
        C3D_TexEnvOpAlpha(env,GPU_TEVOP_A_SRC_ALPHA,GPU_TEVOP_A_SRC_ALPHA,alpha_source);C3D_TexEnvColor(env,layer.tint);
        if(two_uv){
            env=C3D_GetTexEnv(1);C3D_TexEnvSrc(env,C3D_Both,GPU_PREVIOUS,GPU_CONSTANT,0);C3D_TexEnvFunc(env,C3D_Both,GPU_MODULATE);
            C3D_TexEnvColor(env,layer.blend*0x01010101u);
            env=C3D_GetTexEnv(2);C3D_TexEnvSrc(env,C3D_Both,GPU_TEXTURE0,GPU_CONSTANT,GPU_PREVIOUS);C3D_TexEnvFunc(env,C3D_Both,GPU_MULTIPLY_ADD);
            alpha_source=d.format==0||d.format==1?GPU_TEVOP_A_SRC_R:GPU_TEVOP_A_SRC_ALPHA;
            C3D_TexEnvOpAlpha(env,alpha_source,GPU_TEVOP_A_SRC_ALPHA,GPU_TEVOP_A_SRC_ALPHA);C3D_TexEnvColor(env,layer.base);
        }
        raster_state.valid|=STATE_TEXENV;
#ifdef MP_SMOKE_TEST
        ++shield_draws[layer.mode==MP_FRAGMENT_TINT];
#endif
    }else if(d.layer){
        for(unsigned i=0;i<3;++i)C3D_TexEnvInit(C3D_GetTexEnv(i));
        C3D_TexEnv*env=C3D_GetTexEnv(0);
        C3D_TexEnvSrc(env,C3D_RGB,GPU_TEXTURE0,GPU_CONSTANT,GPU_CONSTANT);C3D_TexEnvFunc(env,C3D_RGB,GPU_INTERPOLATE);
        C3D_TexEnvOpRgb(env,GPU_TEVOP_RGB_SRC_COLOR,GPU_TEVOP_RGB_SRC_COLOR,GPU_TEVOP_RGB_SRC_ALPHA);
        C3D_TexEnvColor(env,layer.tint|(layer.blend<<24));
        env=C3D_GetTexEnv(1);
        C3D_TexEnvSrc(env,C3D_RGB,GPU_PREVIOUS,GPU_TEXTURE1,0);C3D_TexEnvFunc(env,C3D_RGB,GPU_SUBTRACT);
        C3D_TexEnvSrc(env,C3D_Alpha,GPU_TEXTURE1,GPU_CONSTANT,GPU_TEXTURE1);C3D_TexEnvFunc(env,C3D_Alpha,GPU_INTERPOLATE);
        GPU_TEVOP_A alpha_source=layer.format==0||layer.format==1?GPU_TEVOP_A_SRC_R:GPU_TEVOP_A_SRC_ALPHA;
        C3D_TexEnvOpAlpha(env,alpha_source,GPU_TEVOP_A_SRC_ALPHA,alpha_source);C3D_TexEnvColor(env,layer.alpha<<24);
        env=C3D_GetTexEnv(2);C3D_TexEnvSrc(env,C3D_Both,GPU_PREVIOUS,GPU_PRIMARY_COLOR,0);C3D_TexEnvFunc(env,C3D_Both,GPU_MODULATE);
        raster_state.valid|=STATE_TEXENV;
#ifdef MP_SMOKE_TEST
        ++layered_draws;
#endif
    }else if(state_needed(STATE_TEXENV,env_key!=raster_state.texenv||((env_key&16)&&d.overlay!=raster_state.overlay)||((env_key&32)&&d.light!=raster_state.light))){
        if(raster_state.texenv&(8|16|32)){C3D_TexEnvInit(C3D_GetTexEnv(1));C3D_TexEnvInit(C3D_GetTexEnv(2));}
        C3D_TexEnv*env=C3D_GetTexEnv(0);C3D_TexEnvInit(env);
        C3D_TexEnvSrc(env,C3D_Both,GPU_PRIMARY_COLOR,0,0);C3D_TexEnvFunc(env,C3D_Both,GPU_REPLACE);
        if(env_key&1){C3D_TexEnvSrc(env,C3D_RGB,GPU_TEXTURE0,GPU_PRIMARY_COLOR,0);C3D_TexEnvFunc(env,C3D_RGB,GPU_MODULATE);}
        if(env_key&2){C3D_TexEnvSrc(env,C3D_Alpha,GPU_TEXTURE0,GPU_PRIMARY_COLOR,0);C3D_TexEnvFunc(env,C3D_Alpha,GPU_MODULATE);}
        if(env_key&4)C3D_TexEnvOpAlpha(env,GPU_TEVOP_A_SRC_R,GPU_TEVOP_A_SRC_ALPHA,0);
        unsigned stage=1;
        if(env_key&32){ /* previous + light * primary alpha, alpha unchanged. */
            env=C3D_GetTexEnv(stage++);C3D_TexEnvInit(env);
            C3D_TexEnvSrc(env,C3D_RGB,GPU_CONSTANT,GPU_PRIMARY_COLOR,GPU_PREVIOUS);C3D_TexEnvFunc(env,C3D_RGB,GPU_MULTIPLY_ADD);
            C3D_TexEnvOpRgb(env,GPU_TEVOP_RGB_SRC_COLOR,GPU_TEVOP_RGB_SRC_ALPHA,GPU_TEVOP_RGB_SRC_COLOR);
            C3D_TexEnvSrc(env,C3D_Alpha,GPU_PREVIOUS,0,0);C3D_TexEnvFunc(env,C3D_Alpha,GPU_REPLACE);
            C3D_TexEnvColor(env,d.light);raster_state.light=d.light;
        }
        if(env_key&16){ /* mix(previous, overlay.rgb, overlay.a), alpha unchanged. */
            env=C3D_GetTexEnv(stage);C3D_TexEnvInit(env);
            C3D_TexEnvSrc(env,C3D_RGB,GPU_CONSTANT,GPU_PREVIOUS,GPU_CONSTANT);C3D_TexEnvFunc(env,C3D_RGB,GPU_INTERPOLATE);
            C3D_TexEnvOpRgb(env,GPU_TEVOP_RGB_SRC_COLOR,GPU_TEVOP_RGB_SRC_COLOR,GPU_TEVOP_RGB_SRC_ALPHA);
            C3D_TexEnvSrc(env,C3D_Alpha,GPU_PREVIOUS,0,0);C3D_TexEnvFunc(env,C3D_Alpha,GPU_REPLACE);
            C3D_TexEnvColor(env,d.overlay);raster_state.overlay=d.overlay;
        }
    }
    raster_state.texenv=env_key;
    /* Texture slots move during eviction; always bind the current object. */
    if(t1){
        /* Two maps may share image storage but have different wrap modes.
         * Citro3D retains texture-object pointers until draw submission. */
        static C3D_Tex bindings[2];static const GPU_TEXTURE_WRAP_PARAM wraps[]={GPU_CLAMP_TO_EDGE,GPU_REPEAT,GPU_MIRRORED_REPEAT};
        bindings[0]=t->tex;bindings[1]=t1->tex;
        C3D_TexSetWrap(&bindings[0],wraps[d.wrap_s%3],wraps[(d.wrap_t&255)%3]);C3D_TexSetWrap(&bindings[1],wraps[layer.wrap_s%3],wraps[layer.wrap_t%3]);
        C3D_TexBind(0,&bindings[0]);C3D_TexBind(1,&bindings[1]);
    }else {
        C3D_TexBind(1,NULL);
        if(t){static const GPU_TEXTURE_WRAP_PARAM wraps[]={GPU_CLAMP_TO_EDGE,GPU_REPEAT,GPU_MIRRORED_REPEAT};C3D_TexSetWrap(&t->tex,wraps[d.wrap_s%3],wraps[(d.wrap_t&255)%3]);C3D_TexBind(0,&t->tex);}
        else C3D_TexBind(0,NULL);
    }
    unsigned depth=!!d.depth|((d.func&7)<<1)|((d.color_mask|(d.write?GPU_WRITE_DEPTH:0))<<4);
    if(state_needed(STATE_DEPTH,depth!=raster_state.depth))C3D_DepthTest(d.depth,depth_comparisons[d.func&7],d.color_mask|(d.write?GPU_WRITE_DEPTH:0));
    raster_state.depth=depth;
    if(state_needed(STATE_BLEND,d.blend!=raster_state.blend||d.src!=raster_state.src||d.dst!=raster_state.dst))raster_blend(d.blend,d.src,d.dst);
    raster_state.blend=d.blend;raster_state.src=d.src;raster_state.dst=d.dst;
    trace_draw(frame_number,submitted,draw_indices,d.index_count,t?t->tex.data:NULL,t1?t1->tex.data:NULL,(d.points?1:0)|(d.layer?2:0)|(stereo_active?4:0));
    if(stereo_active){
        float scale=d.convergence>0?mp_native_stereo_depth*MP_STEREO_PIXELS_PER_SLIDER/width:0;
#ifdef MP_SMOKE_TEST
        ++stereo_reuse_draws[reuse];stereo_reuse_vertices[reuse]+=count;
        if(reuse){
            /* Reuse the fallback vertex program with no eye shift, then let
             * GS apply both shifts. Share its DVLP so switching paths does
             * not repeatedly upload the full vertex instruction stream. */
            if(!stereo_reuse_shared_disable)stereo_shift(0,0);
            if(!stereo_reuse_viewport)C3D_SetViewport(0,400-width,240,2*width);
            stereo_reuse_viewport=1;
            C3D_SetScissor(GPU_SCISSOR_NORMAL,0,400-width,240,400+width);
            unsigned combined_clip[4]={0,400-width,240,400+width};memcpy(raster_state.clip,combined_clip,sizeof(combined_clip));
            float bias=-scale*d.convergence,center=200.f/width;
            if(!stereo_reuse_parameters_reference){scale=mp_stereo_fixed_float(scale);bias=mp_stereo_fixed_float(bias);center=mp_stereo_fixed_float(center);}
            C3D_FVUnifSet(GPU_GEOMETRY_SHADER,0,scale,bias,.5f,center);
            draw_count+=draw_with_alpha(&d,0,d.index_count);
            render_vertex_count+=count;native_detail_end(3,measured);submit_early_prefix();return;
        }
        if(stereo_reuse_viewport){
            C3D_SetViewport(0,(stereo_eye?0:400)+(400-width)/2,240,width);stereo_reuse_viewport=0;
        }
#endif
        if(stereo_eye)scale=-scale;
        stereo_shift(scale,d.convergence);
        draw_count+=draw_with_alpha(&d,0,d.index_count);
        if(left_only){
            ++results_capture_draws;results_capture_vertices+=count;
            render_vertex_count+=count;native_detail_end(3,measured);submit_early_prefix();return;
        }
        /* Preserve per-eye draw order, but start each material in the eye
         * where the previous one finished. Only one viewport/scissor switch
         * is needed for a pair. Frame setup, copies and clears reset the eye. */
        stereo_eye^=1;
        int offset=stereo_eye?-400:400;clip[1]+=offset;clip[3]+=offset;
        C3D_SetViewport(0,(stereo_eye?0:400)+(400-width)/2,240,width);
        C3D_SetScissor(GPU_SCISSOR_NORMAL,clip[0],clip[1],clip[2],clip[3]);
        memcpy(raster_state.clip,clip,sizeof(clip));
        stereo_shift(-scale,d.convergence);
        draw_count+=draw_with_alpha(&d,0,d.index_count);
#ifdef MP_SMOKE_TEST
        ++stereo_pairs;++stereo_eye_switches;
        if(stereo_order_reference){
            if(stereo_eye){clip[1]+=400;clip[3]+=400;}
            screen_viewport(width);C3D_SetScissor(GPU_SCISSOR_NORMAL,clip[0],clip[1],clip[2],clip[3]);
            memcpy(raster_state.clip,clip,sizeof(clip));stereo_shift(0,0);++stereo_eye_switches;
        }
#endif
        render_vertex_count+=count;
    }else draw_count+=draw_with_alpha(&d,0,d.index_count);
    render_vertex_count+=count;native_detail_end(3,measured);
    submit_early_prefix();
}
#ifdef MP_SMOKE_TEST
static int efb_release_one(const EfbTexture*keep);
/* The render target a fixture draws to. In a match, retained framebuffer
 * copies and promoted textures yield VRAM until it fits: first those that
 * this frame did not use, then, once its queued draws are finished, the rest. */
static C3D_RenderTarget*fixture_target(int width,int height,C3D_DEPTHTYPE depth){
    C3D_RenderTarget*made;int finished=0;
    while(!(made=C3D_RenderTargetCreate(width,height,GPU_RB_RGBA8,depth))){
        if(efb_release_one(NULL)||texture_vram_release_one(1))continue;
        if(finished)break;
        texture_barrier();finished=1;
        for(unsigned i=0;i<EFB_SLOTS;++i)efb_textures[i].texture.frame=0;
    }
    return made;
}
#include "point_verify.h"
#include "cull_verify.h"
#include "blend_verify.h"
#include "raster_state_verify.h"
#include "efb_discard_verify.h"
#include "results_capture_verify.h"
#include "layered_verify.h"
#include "shield_verify.h"
#include "stereo_verify.h"
#include "shader_verify.h"
#include "clamped_verify.h"
#include "lighting_verify.h"
#ifdef MP_UNLIT_AFFINE_SHADER
#include "unlit_affine_verify.h"
#endif
#ifdef MP_AFFINE_IDENTITY_SHADER
#include "affine_verify.h"
#endif
#include "render_benchmark.h"
#endif
void mp_renderer_end(void){if(frame_pending)renderer_begin();if(!frame_active)return;
#ifdef MP_BANNER_CAPTURE
    banner_capture_end();
#endif
#ifdef MP_SMOKE_TEST
    /* A fixture that fails reaches the panic path, which renders: not again. */
    static int fixture_running;
    if(!fixture_running){fixture_running=1;
    if(shader_verify)verify_shader_paths();
    if(clamped_verify)verify_clamped_paths();
    if(lighting_verify)verify_lighting_paths();
#ifdef MP_UNLIT_AFFINE_SHADER
    if(unlit_affine_verify)verify_unlit_affine_paths();
#endif
#ifdef MP_AFFINE_IDENTITY_SHADER
    if(affine_verify)verify_affine_paths();
#endif
    if(stereo_verify)verify_stereo();
    if(native_geometry_lru_validate)native_geometry_check_lru();
    if(layered_verify)verify_layered_material();
    if(shield_verify)verify_shield_material();
    if(raster_state_verify)verify_raster_state();
    if(efb_discard_verify)verify_efb_discard();
    if(results_capture_verify)verify_results_capture();
    if(point_verify)verify_points();
    if(cull_verify)verify_culling();
    if(blend_verify)verify_blending();
    if(efb_verify&2){
        /* Test RGB565 against the completed color frame even when no fighter
         * currently uses refraction. The synthetic texture is never sampled
         * by the game and no game state or source framebuffer is changed. */
        const u32 q[16]={(u32)&efb_verify,0,0,640,480,320,240,4,0,0,0,0,0,1,0,320};
        gpu_efb_copy(q);
    }
    fixture_running=0;}
#endif
    if(stereo_active){eye_output[0]->used=true;eye_output[1]->used=true;}
    __atomic_store_n(&frame_draws,stereo_active?draw_count:draw_count*5/3,__ATOMIC_RELAXED);
#ifdef MP_GPU_PROBE
    gpu_probe_frame_end(draw_count,render_vertex_count);
#endif
    if(hold_frame){hold_frame=0;frame_held=1;
        if(stereo_active){C3D_RenderTargetDetachOutput(eye_output[0]);C3D_RenderTargetDetachOutput(eye_output[1]);}
        else C3D_RenderTargetDetachOutput(mono_target);}
    flush_dynamic();C3D_FrameEnd(0);gpu_queue_pending=1;frame_active=0;
    texture_warm_tick();
    if(frame_number%60==0){char text[160];snprintf(text,sizeof(text),"GPU/60 frames wait=%.2f ms; completed tail mean=%.2f ms (%u queues)\n",gpu_wait_ticks*1000.0/SYSCLOCK_ARM11/60,gpu_queue_samples?gpu_draw_ms/gpu_queue_samples:0,gpu_queue_samples);mp_native_log(text);gpu_wait_ticks=0;gpu_draw_ms=0;gpu_queue_samples=0;}
    if(frame_number%60==0){static unsigned starts;static u64 wait,span;char text[180];
        snprintf(text,sizeof(text),"Early GPU/60 frames prefixes=%u wait=%.2f ms span=%.2f ms (span includes CPU overlap)\n",
            mp_early_queue_starts-starts,(mp_early_queue_wait_ticks-wait)*1000.0/SYSCLOCK_ARM11/60,(mp_early_queue_span_ticks-span)*1000.0/SYSCLOCK_ARM11/60);
        mp_native_log(text);starts=mp_early_queue_starts;wait=mp_early_queue_wait_ticks;span=mp_early_queue_span_ticks;}
    if(frame_number%120==0){static unsigned runs,appends,capacity;char text[144];
        snprintf(text,sizeof(text),"GPU batches/120 frames runs=%u appends=%u queue-capacity fallbacks=%u\n",
            mp_early_queue_runs-runs,mp_early_queue_appends-appends,mp_early_queue_capacity-capacity);
        mp_native_log(text);runs=mp_early_queue_runs;appends=mp_early_queue_appends;capacity=mp_early_queue_capacity;}
    if(frame_number%120==0){char text[120];snprintf(text,sizeof(text),"Results captures: unused eye draws=%u vertices=%u omitted (cumulative)\n",results_capture_draws,results_capture_vertices);mp_native_log(text);}
#ifdef MP_ASYNC_PRESENTATION
    if(frame_number%120==0){char text[128];
        snprintf(text,sizeof(text),"Deferred GPU presentations=%u retired=%u\n",mp_early_queue_deferrals,mp_early_queue_retirements);mp_native_log(text);}
#endif
    if(frame_number%60==0){char text[200];snprintf(text,sizeof(text),"GPU geometry hits=%u bytes=%u dynamic vertices=%u EFB copies=%u texture-matrix draws=%u vertices=%u reuses=%u\n",native_geometry_hits,native_geometry_bytes,vertex_count,efb_gpu_copies,texture_matrix_draws,texture_matrix_vertices,texture_matrix_reuses);mp_native_log(text);}
    if(frame_number%60==0){char text[260];snprintf(text,sizeof(text),"Textures=%u bytes=%u barriers=%u stream barriers=%u linear free=%u; VRAM textures=%u bytes promotions=%u releases=%u free=%u; 16-bit uploads rgb565=%u rgba5551=%u kept rgba8=%u\n",texture_count,texture_bytes,texture_barriers,stream_barriers,(unsigned)linearSpaceFree(),mp_vram_texture_bytes,mp_vram_promotions,mp_vram_releases,(unsigned)vramSpaceFree(),texture_compact_counts[1],texture_compact_counts[2],texture_compact_counts[0]);mp_native_log(text);}
    if(frame_number%300==0){char text[140];snprintf(text,sizeof(text),"Texture uploads=%u capacity evictions=%u; generated mip chains=%u bytes=%u\n",texture_uploads,texture_evictions,mp_texture_mip_chains,mp_texture_mip_bytes);mp_native_log(text);}
    if(frame_number%300==0){char text[196];snprintf(text,sizeof(text),"Framebuffer CPU copies=%u pixels=%u discarded=%u readback=%.2f ms conversion=%.2f ms; GPU copies=%u fallbacks=%u coverage=%u depth=%u\n",efb_cpu_copies,efb_cpu_output_pixels,efb_discarded_copies,efb_readback_ticks/40500.0,efb_conversion_ticks/40500.0,efb_gpu_copies,efb_gpu_fallbacks,efb_coverage_passes,efb_depth_copies);mp_native_log(text);}
    if(frame_number%300==0){char text[200];snprintf(text,sizeof(text),"Shader vertices constant=%u unlit=%u full=%u; palette rows sent=%u skipped=%u\n",shader_shortcut_vertices[0],shader_shortcut_vertices[1],shader_shortcut_vertices[2],palette_rows_sent,palette_rows_skipped);mp_native_log(text);}
    if(frame_number%300==0){char text[128];snprintf(text,sizeof(text),"Unit attenuation lights=%u vertex evaluations skipped=%u\n",unit_attenuation_lights,unit_attenuation_vertices);mp_native_log(text);}
    if(frame_number%60==0){char text[100];snprintf(text,sizeof(text),"GPU command peak=%u bytes, capacity=%u, barriers=%u\n",command_peak_bytes,COMMAND_BUFFER_BYTES,command_barriers);mp_native_log(text);}
}
void mp_native_texture_invalidate(void){++texture_generation;}
void mp_native_frame_texture_visibility(void){
#ifdef MP_SMOKE_TEST
    if(framebuffer_range_disable)++texture_generation;
#endif
}
/* The shadow and refraction captures are consumed by the GPU in this frame.
 * Copy the native tile rows with DMA, then crop/quantize on the GPU. Other
 * callers retain the CPU-visible GameCube byte layout below. */
#ifdef MP_SMOKE_TEST
/* Capture the exact source and result of one copy, before either can change.
 * This is deliberately absent from the hardware build. */
static void verify_efb_copy(const u32*q,EfbTexture*slot){
    unsigned bit=q[7]==4?2:1;if(!(efb_verify&bit))return;
    unsigned size=slot->texture.tex.width*slot->texture.tex.height*4;
    u8*source=linearAlloc(240*400*4),*result=linearAlloc(size);
    if(!source||!result)mp_native_panic("EFB verification allocation failed");
    flush_dynamic();
    C3D_SyncDisplayTransfer(target->frameBuf.colorBuf,GX_BUFFER_DIM(240,400),(u32*)source,GX_BUFFER_DIM(240,400),0);
    unsigned dims=GX_BUFFER_DIM(slot->texture.tex.width,slot->texture.tex.height);
    C3D_SyncDisplayTransfer(slot->target->frameBuf.colorBuf,dims,(u32*)result,dims,
        GX_TRANSFER_IN_FORMAT(q[7]==4?GX_TRANSFER_FMT_RGB565:GX_TRANSFER_FMT_RGBA4));
    bool used=target->used;target->used=false;C3D_FrameEnd(0);MP_AUDIO_TRACE(2,C3D_FrameBegin(0));target->used=used;
    GSPGPU_InvalidateDataCache(source,240*400*4);GSPGPU_InvalidateDataCache(result,size);
    u8*copy=malloc(size>240*400*4?size:240*400*4);
    if(!copy)mp_native_panic("EFB verification CPU allocation failed");
    for(unsigned part=0;part<3;++part){
        char path[100];snprintf(path,sizeof(path),"sdmc:/3ds/melee/efb-%x-%u.bin",q[7],part);
        unsigned n=part==0?14*4:part==1?240*400*4:size;
        const volatile u8*p=part==0?(const u8*)q:part==1?source:result;
        for(unsigned i=0;i<n;++i)copy[i]=p[i];
        FILE*f=fopen(path,"wb");if(!f)mp_native_panic("EFB verification output failed");
        fwrite(copy,1,n,f);fclose(f);
    }
    {char path[100];snprintf(path,sizeof(path),"sdmc:/3ds/melee/efb-%x-width.txt",q[7]);FILE*f=fopen(path,"w");if(f){fprintf(f,"%u\n",q[15]);fclose(f);}}
    free(copy);linearFree(source);linearFree(result);efb_verify&=~bit;
}
#endif
/* Alpha of the copy source: 0 where the depth is still the far clear, 255
 * where anything has been drawn since. GX titles copy color and Z24X8 depth
 * of one fighter at a time and use the depth to mask it; PICA cannot replace
 * fragment depth, so those overlays composite with this alpha instead. */
static void efb_coverage_alpha(const u32*q){
    if(stereo_active)stereo_shift(0,0);
    screen_viewport(q[15]);
    C3D_SetScissor(GPU_SCISSOR_DISABLE,0,0,0,0);
    bind_program(0);C3D_CullFace(GPU_CULL_NONE);
    reserve_dynamic(12,0);
    float x0=q[1]/320.f-1,y0=1-q[2]/240.f,x1=(q[1]+q[3])/320.f-1,y1=1-(q[2]+q[4])/240.f;
    unsigned corner[]={0,1,2,0,2,3};float xy[4][2]={{x0,y0},{x0,y1},{x1,y1},{x1,y0}};
    /* The far clear is depth 0; this quad lies just in front of it. */
    for(unsigned i=0;i<12;++i){Vertex*v=&vertices[vertex_count+i];memset(v,0,sizeof(*v));v->n[3]=-1;
        v->p[0]=xy[corner[i%6]][1];v->p[1]=-xy[corner[i%6]][0];v->p[2]=-1.f/65536;v->p[3]=1;v->c[3]=i<6?0.f:1.f;}
    for(int i=0;i<6;++i)C3D_TexEnvInit(C3D_GetTexEnv(i));
    C3D_TexEnv*env=C3D_GetTexEnv(0);C3D_TexEnvSrc(env,C3D_Both,GPU_PRIMARY_COLOR,0,0);C3D_TexEnvFunc(env,C3D_Both,GPU_REPLACE);
    C3D_AlphaTest(false,GPU_ALWAYS,0);C3D_StencilTest(false,GPU_ALWAYS,0,255,255);
    C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_ONE,GPU_ZERO,GPU_ONE,GPU_ZERO);
    vertex_base(0);
    C3D_DepthTest(true,GPU_GREATER,GPU_WRITE_ALPHA);C3D_DrawArrays(GPU_TRIANGLES,vertex_count,6);
    C3D_DepthTest(true,GPU_LEQUAL,GPU_WRITE_ALPHA);C3D_DrawArrays(GPU_TRIANGLES,vertex_count+6,6);
    vertex_count+=12;render_vertex_count+=12;draw_count+=2;++efb_coverage_passes;
    raster_state_invalidate();
}
static int efb_release_one(const EfbTexture*keep){
    EfbTexture*victim=NULL;
    for(unsigned i=0;i<EFB_SLOTS;++i){EfbTexture*e=&efb_textures[i];
        if(e==keep||!e->texture.tex.data||e->texture.frame>=frame_number)continue;
        if(!victim||(!e->copied_frame&&victim->copied_frame)||(!e->copied_frame==!victim->copied_frame&&e->texture.frame<victim->texture.frame))victim=e;}
    if(!victim)return 0;
    C3D_TexDelete(&victim->texture.tex);memset(&victim->texture.tex,0,sizeof(victim->texture.tex));
    victim->texture.image=0;victim->copied_frame=0;return 1;
}
/* Render a framebuffer copy into a VRAM texture. Returns 0 when the format
 * needs the CPU conversion or no VRAM is available. */
static int gpu_efb_copy(const u32*q){
    unsigned fmt=q[7],alpha=(q[14]&3)!=0,image_format;GPU_TEXCOLOR format;
    if(efb_gpu_disable||q[1]+q[3]>640||q[2]+q[4]>480)return 0;
    switch(fmt){
    case 4:format=GPU_RGB565;image_format=4;break;
    case 0x20:format=GPU_RGBA4;image_format=0;break;
    /* RGB5A3 is 5-bit opaque color or 4-bit color with alpha. */
    case 5:format=!alpha?GPU_RGB565:(q[14]&1)?GPU_RGBA8:GPU_RGBA5551;image_format=5;break;
    case 6:format=GPU_RGBA8;image_format=6;break;
    default:return 0;
    }
    if(stereo_active)stereo_shift(0,0);
    unsigned w=q[5],h=q[6],ew=w,eh=h,pw=8,ph=8,rw=q[15];
    /* A large copy keeps the rendered resolution rather than upsampling to
     * the GameCube size (a 640x480 copy holds at most 400x240 pixels). */
    if(w>256||h>256){
        unsigned sw=(q[3]*rw+639)/640,sh=(q[4]+1)/2;
        if(sw&&sw<ew)ew=sw;if(sh&&sh<eh)eh=sh;
    }
    while(pw<ew)pw*=2;while(ph<eh)ph*=2;
    /* Reuse this image's slot, else a retired one, else the least recently
     * used. A slot drawn this frame is only overwritten in place: queued
     * draws still reference its texture. */
    EfbTexture*slot=NULL;
    for(unsigned i=0;i<EFB_SLOTS;++i)if(efb_textures[i].texture.image==q[0]&&efb_textures[i].texture.tex.data){slot=&efb_textures[i];break;}
    if(!slot)for(unsigned i=0;i<EFB_SLOTS;++i){EfbTexture*e=&efb_textures[i];
        if(e->texture.frame>=frame_number&&e->texture.tex.data)continue;
        if(!slot||(!e->copied_frame&&slot->copied_frame)||(!e->copied_frame==!slot->copied_frame&&e->texture.frame<slot->texture.frame))slot=e;}
    if(!slot)return 0;
    Texture*t=&slot->texture;
    if(!t->tex.data||t->tex.width!=pw||t->tex.height!=ph||t->tex.fmt!=format){
        if(t->tex.data&&t->frame>=frame_number)return 0;
        if(t->tex.data)C3D_TexDelete(&t->tex);memset(&t->tex,0,sizeof(t->tex));t->image=0;slot->copied_frame=0;
        /* Older copies and promoted textures yield VRAM (texture_vram.h). */
        while(!C3D_TexInitVRAM(&t->tex,pw,ph,format))if(!efb_release_one(slot)&&!texture_vram_release_one(1))return 0;
        if(slot->target)C3D_FrameBufTex(&slot->target->frameBuf,&t->tex,GPU_TEXFACE_2D,0);
        else slot->target=C3D_RenderTargetCreateFromTex(&t->tex,GPU_TEXFACE_2D,0,(C3D_DEPTHTYPE){.__i=-1});
        if(!slot->target){C3D_TexDelete(&t->tex);memset(&t->tex,0,sizeof(t->tex));return 0;}
    }
    if(!efb_capture.data){if(!C3D_TexInit(&efb_capture,256,512,GPU_RGBA8))return 0;
        memset(efb_capture.data,0,efb_capture.size);C3D_TexFlush(&efb_capture);
        C3D_TexSetFilter(&efb_capture,GPU_NEAREST,GPU_NEAREST);C3D_TexSetWrap(&efb_capture,GPU_CLAMP_TO_EDGE,GPU_CLAMP_TO_EDGE);}
    if(q[14]&2)efb_coverage_alpha(q);
    reserve_dynamic(24,0);
    flush_dynamic();
    /* Transfer only the framebuffer tile rows (screen columns) the source
     * covers. A tile row is 240*8 RGBA pixels; the capture texture pads each
     * to 256 to form a valid PICA texture. Units are 16 bytes. */
    {   float left=(400-rw)*.5f,scale=rw/640.f;
        int first=(int)(left+q[1]*scale)-2,last=(int)(left+(q[1]+q[3])*scale)+2;
        if(first<0)first=0;if(last>400)last=400;
        unsigned row0=first/8,row1=(last+7)/8;if(row1>50)row1=50;if(row1<=row0)row1=row0+1;
        C3D_SyncTextureCopy((u32*)((u8*)target->frameBuf.colorBuf+row0*240*8*4),GX_BUFFER_DIM(240*8*4/16,0),
            (u32*)((u8*)efb_capture.data+row0*256*8*4),GX_BUFFER_DIM(240*8*4/16,16*8*4/16),(row1-row0)*240*8*4,8);
    }
    raster_state_invalidate();C3D_FrameDrawOn(slot->target);C3D_SetScissor(GPU_SCISSOR_DISABLE,0,0,0,0);
    /* A picture averages the pixels each of its texels covers: sample between
     * them, linearly. Other copies take the pixel GX would. */
    unsigned picture=(q[14]&4)!=0;float centre=picture?0.f:.5f;
    C3D_TexSetFilter(&efb_capture,picture?GPU_LINEAR:GPU_NEAREST,picture?GPU_LINEAR:GPU_NEAREST);
    bind_program(0);C3D_CullFace(GPU_CULL_NONE);C3D_TexBind(0,&efb_capture);
    for(int i=0;i<6;++i)C3D_TexEnvInit(C3D_GetTexEnv(i));
    C3D_TexEnv*env=C3D_GetTexEnv(0);C3D_TexEnvSrc(env,C3D_Both,GPU_TEXTURE0,0,0);C3D_TexEnvFunc(env,C3D_Both,GPU_REPLACE);
    if(fmt==0x20){C3D_TexEnvOpRgb(env,GPU_TEVOP_RGB_SRC_R,0,0);C3D_TexEnvOpAlpha(env,GPU_TEVOP_A_SRC_R,0,0);}
    /* An EFB without alpha reads as opaque. */
    else if(!alpha){C3D_TexEnvSrc(env,C3D_Alpha,GPU_CONSTANT,0,0);C3D_TexEnvColor(env,0xffffffff);}
    C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);C3D_AlphaTest(false,GPU_ALWAYS,0);C3D_StencilTest(false,GPU_ALWAYS,0,255,255);
    C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_ONE,GPU_ZERO,GPU_ONE,GPU_ZERO);
    /* The image fills uw x vh texels; edges are replicated into the padding
     * so clamped sampling beyond the image matches GX. */
    float rects[4][4]={{0,0,ew,eh},{ew,0,pw,eh},{0,eh,ew,ph},{ew,eh,pw,ph}};unsigned corner[]={0,1,2,0,2,3},count=0;
    for(unsigned r=0;r<4;++r){float*b=rects[r];if(b[0]>=b[2]||b[1]>=b[3])continue;
        float xy[4][2]={{b[0],b[1]},{b[0],b[3]},{b[2],b[3]},{b[2],b[1]}};
        for(unsigned i=0;i<6;++i){Vertex*v=&vertices[vertex_count+count++];memset(v,0,sizeof(*v));
            float x=xy[corner[i]][0],y=xy[corner[i]][1];v->p[0]=2*x/pw-1;v->p[1]=1-2*y/ph;v->p[2]=-.5f;v->p[3]=1;v->n[3]=-1;
            for(int j=0;j<4;++j)v->c[j]=1;
            if(b[0]>=ew)x=ew-.5f;if(b[1]>=eh)y=eh-.5f;
            v->t[0]=(240-(q[2]+(y-centre)*q[4]/eh)*.5f-.0001f)/256.f;
            v->t[1]=1-((400-rw)*.5f+(q[1]+(x-centre)*q[3]/ew)*(rw/640.f))/512.f-.000001f;
        }
    }
    vertex_base(0);C3D_DrawArrays(GPU_TRIANGLES,vertex_count,count);vertex_count+=count;render_vertex_count+=count;++draw_count;
    C3D_TexSetFilter(&t->tex,GPU_LINEAR,GPU_LINEAR);C3D_TexSetWrap(&t->tex,GPU_CLAMP_TO_EDGE,GPU_CLAMP_TO_EDGE);
    t->image=q[0];t->w=w;t->h=h;t->uw=ew;t->vh=eh;t->format=image_format;t->source_bytes=mp_texture_source_bytes(image_format,w,h);
    t->frame=frame_number;slot->copied_frame=frame_number;slot->serial=++efb_serial;
#ifdef MP_SMOKE_TEST
    if(q[0]!=(u32)&efb_verify) /* synthetic self-test destination */
#endif
    efb_tag_write(slot);
#ifdef MP_SMOKE_TEST
    verify_efb_copy(q,slot);
#endif
    C3D_FrameDrawOn(target);screen_viewport(render_width);for(int i=0;i<6;++i)C3D_TexEnvInit(C3D_GetTexEnv(i));
    raster_state_invalidate();
    ++efb_gpu_copies;return 1;
}
static void efb_copy_cpu_reference(const u32*q,const u32*source,unsigned screen_width){
    unsigned w=q[5],h=q[6],fmt=q[7],bw=4,bh=4,bytes=32;
    if(fmt==0||fmt==0x20){bw=bh=8;}
    else if(fmt==1||fmt==2||fmt==0x22||fmt==0x27||fmt==0x28||fmt==0x29||fmt==0x2a)bw=8;
    else if(fmt==6)bytes=64;
    unsigned pitch=(w+bw-1)/bw;u8*dst=(void*)q[0];
    memset(dst,0,pitch*((h+bh-1)/bh)*bytes);
    unsigned source_x[1024],tile_x[1024];
    for(unsigned x=0;x<w;++x){unsigned sx=(400-screen_width)/2+(q[1]+x*q[3]/w)*screen_width/640;if(sx>=400)sx=399;source_x[x]=sx*240;tile_x[x]=(x/bw)*bytes;}
    for(unsigned y=0;y<h;++y){
        unsigned sy=(q[2]+y*q[4]/h)*240/480;if(sy>=240)sy=239;
        const u32*row=source+239-sy;u8*tile_row=dst+(y/bh)*pitch*bytes;unsigned row_index=(y&(bh-1))*bw;
        for(unsigned x=0;x<w;++x){
        u32 color=row[source_x[x]];unsigned r=color>>24,g=(color>>16)&255,b=(color>>8)&255,a=color&255;
        unsigned k=row_index+(x&(bw-1));u8*p=tile_row+tile_x[x];
        unsigned intensity=(77*r+150*g+29*b)>>8,v=0;
        switch(fmt){
        case 0:case 0x20:v=(fmt==0?intensity:r)>>4;p[k/2]|=v<<((k&1)?0:4);continue;
        case 1:p[k]=intensity;continue;
        case 2:case 0x22:p[k]=(a&0xf0)|((fmt==2?intensity:r)>>4);continue;
        case 3:case 0x23:v=(a<<8)|(fmt==3?intensity:r);break;
        case 4:v=((r>>3)<<11)|((g>>2)<<5)|(b>>3);break;
        case 5:v=a>=224?0x8000|((r>>3)<<10)|((g>>3)<<5)|(b>>3):((a>>5)<<12)|((r>>4)<<8)|((g>>4)<<4)|(b>>4);break;
        case 6:p[2*k]=a;p[2*k+1]=r;p[32+2*k]=g;p[32+2*k+1]=b;continue;
        case 0x27:p[k]=a;continue;case 0x28:p[k]=r;continue;case 0x29:p[k]=g;continue;case 0x2a:p[k]=b;continue;
        case 0x2b:v=(g<<8)|r;break;case 0x2c:v=(b<<8)|g;break;
        }p[2*k]=v>>8;p[2*k+1]=v;
    }}
}
/* Copy the completed PICA render target back into the tiled, big-endian
 * texture layout expected by HSD shadow and refraction passes. */
static void efb_copy(const u32*request);
void mp_native_efb_copy(const u32*request)
{
    unsigned site=mp_translator_site;mp_translator_site=7;
    efb_copy(request);
    mp_translator_site=site;
}
static void efb_copy(const u32*request)
{
    renderer_begin();
    raster_state_invalidate();
    u32 q[16];for(unsigned i=0;i<16;++i)q[i]=read32(request+i);
    /* Map GX columns with the issuing camera's display width. */
    if(q[15]!=320&&q[15]!=400)q[15]=render_width;
    unsigned w=q[5],h=q[6],fmt=q[7];
    if(!q[0]||!w||!h||w>1024||h>1024)mp_native_panic("Invalid GX framebuffer copy extent");
    unsigned depth=0;
    switch(fmt){case 0:case 1:case 2:case 3:case 4:case 5:case 6:case 0x20:
        case 0x22:case 0x23:case 0x27:case 0x28:case 0x29:case 0x2a:case 0x2b:case 0x2c:break;
    /* Depth copies feed GX Z textures, which PICA cannot apply (fragment
     * depth is not programmable); the overlays composite by coverage alpha.
     * Leave the destination untouched and still perform the clear. */
    case 0x11:case 0x13:case 0x16:case 0x30:case 0x39:case 0x3a:case 0x3c:depth=1;break;
    default:{static unsigned reported;if(!reported++){char text[96];snprintf(text,sizeof(text),"Unsupported GX framebuffer copy format %x ignored\n",fmt);mp_native_log(text);}depth=1;}
    }
    for(unsigned i=0;i<EFB_SLOTS;++i)if(mp_texture_source_overlap(efb_textures[i].texture.image,efb_textures[i].texture.source_bytes,0,0,q[0],mp_texture_source_bytes(fmt,w,h)))efb_textures[i].copied_frame=0;
    if(depth){++efb_depth_copies;goto clear;}
    if(q[13]==2&&q[8]
#ifdef MP_SMOKE_TEST
       &&!efb_discard_disable
#endif
    ){
#ifdef MP_SMOKE_TEST
        discarded_image=q[0];discarded_image_bytes=mp_texture_source_bytes(fmt,w,h);
#endif
        ++efb_discarded_copies;goto clear;
    }
#ifdef MP_SMOKE_TEST
    if(mp_texture_source_overlap(discarded_image,discarded_image_bytes,0,0,q[0],mp_texture_source_bytes(fmt,w,h)))discarded_image=discarded_image_bytes=0;
#endif
    if(q[13]!=4){
        if(gpu_efb_copy(q)){framebuffer_texture_visibility(q);goto clear;}
        if(fmt==4||fmt==5||fmt==6||fmt==0x20)++efb_gpu_fallbacks;
    }
    ++efb_cpu_copies;efb_cpu_output_pixels+=w*h;
    if(q[14]&2)efb_coverage_alpha(q);
    unsigned readback_start=mp_native_ticks();
#ifdef MP_SMOKE_TEST
    ++framebuffer_cpu_calls;framebuffer_cpu_pixels+=(unsigned long long)w*h;
#endif
    if(!efb_pixels)efb_pixels=linearAlloc(400*240*4);
    if(!efb_pixels)mp_native_panic("Framebuffer readback allocation failed");
    flush_dynamic();
    C3D_SyncDisplayTransfer(target->frameBuf.colorBuf,GX_BUFFER_DIM(240,400),efb_pixels,GX_BUFFER_DIM(240,400),0);
    /* Submit without presenting: this is a render pass inside a game frame.
     * FrameBegin waits for both the draw and transfer before CPU conversion. */
    bool used=target->used;target->used=false;C3D_FrameEnd(0);MP_AUDIO_TRACE(2,C3D_FrameBegin(0));target->used=used;
    GSPGPU_InvalidateDataCache(efb_pixels,400*240*4);
    /* An EFB without alpha reads as opaque (the PICA target keeps stale alpha). */
    if(!(q[14]&3)&&(fmt==2||fmt==3||fmt==5||fmt==6||fmt==0x22||fmt==0x23||fmt==0x27))
        for(unsigned i=0;i<400*240;++i)efb_pixels[i]|=0xff;
    unsigned conversion_start=mp_native_ticks();efb_readback_ticks+=(u32)(conversion_start-readback_start);
    unsigned converted=0;
#ifdef MP_SMOKE_TEST
    unsigned verify=(efb_rgb565_validate&&fmt==4)||(efb_rgb5a3_validate&&fmt==5),start=verify?mp_native_ticks():0;
#endif
    if(fmt==4){
#ifdef MP_SMOKE_TEST
        if(!efb_rgb565_disable)
#endif
        converted=mp_efb_rgb565((void*)q[0],efb_pixels,w,h,q[1],q[2],q[3],q[4],q[15]);
    }
    if(fmt==5){
#ifdef MP_SMOKE_TEST
        if(!efb_rgb5a3_disable)
#endif
        converted=mp_efb_rgb5a3((void*)q[0],efb_pixels,w,h,q[1],q[2],q[3],q[4],q[15]);
    }
    if(!converted)efb_copy_cpu_reference(q,efb_pixels,q[15]);
    efb_conversion_ticks+=(u32)(mp_native_ticks()-conversion_start);
#ifdef MP_SMOKE_TEST
    if(verify){
        unsigned primary_ticks=mp_native_ticks()-start,size=((w+3)/4)*((h+3)/4)*32;
        void*other=memalign(32,size);if(!other)mp_native_panic("Framebuffer comparison allocation failed");
        u32 otherq[14];memcpy(otherq,q,sizeof(otherq));otherq[0]=(u32)other;
        start=mp_native_ticks();
        if(converted)efb_copy_cpu_reference(otherq,efb_pixels,q[15]);
        else if(!(fmt==4?mp_efb_rgb565(other,efb_pixels,w,h,q[1],q[2],q[3],q[4],q[15]):mp_efb_rgb5a3(other,efb_pixels,w,h,q[1],q[2],q[3],q[4],q[15])))mp_native_panic("Framebuffer comparison extent rejected");
        unsigned other_ticks=mp_native_ticks()-start;
        if(memcmp((void*)q[0],other,size))mp_native_panic("16-bit framebuffer copy differs from original conversion");
        unsigned*ticks=fmt==4?efb_rgb565_ticks:efb_rgb5a3_ticks;
        ticks[converted?0:1]+=primary_ticks;ticks[converted?1:0]+=other_ticks;
        if(fmt==4){++efb_rgb565_checks;efb_rgb565_pixels+=w*h;}
        else{++efb_rgb5a3_checks;efb_rgb5a3_pixels+=w*h;}
        free(other);
    }
#endif
    framebuffer_texture_visibility(q);
clear:
    if(q[8]&&(q[11]||q[12])){
        if(stereo_active)stereo_shift(0,0);
        if(stereo_active||render_width!=q[15])screen_viewport(q[15]);
        /* Copy-clear uses its own source rectangle, independently of GX's
         * raster scissor. The next normal draw reapplies that scissor. */
        C3D_SetScissor(GPU_SCISSOR_DISABLE,0,0,0,0);
        bind_program(0);C3D_CullFace(GPU_CULL_NONE);
        reserve_dynamic(6,0);
        float x0=q[1]/320.f-1,y0=1-q[2]/240.f,x1=(q[1]+q[3])/320.f-1,y1=1-(q[2]+q[4])/240.f;
        float z=q[10]/16777215.f-1;unsigned corner[]={0,1,2,0,2,3};
        float xy[4][2]={{x0,y0},{x0,y1},{x1,y1},{x1,y0}};
        for(int i=0;i<6;++i){Vertex*v=&vertices[vertex_count+i];memset(v,0,sizeof(*v));v->n[3]=-1;v->p[0]=xy[corner[i]][1];v->p[1]=-xy[corner[i]][0];v->p[2]=z;v->p[3]=1;for(int j=0;j<4;++j)v->c[j]=((q[9]>>(24-8*j))&255)/255.f;}
        for(int i=0;i<6;++i)C3D_TexEnvInit(C3D_GetTexEnv(i));
        C3D_TexEnv*env=C3D_GetTexEnv(0);C3D_TexEnvSrc(env,C3D_Both,GPU_PRIMARY_COLOR,0,0);C3D_TexEnvFunc(env,C3D_Both,GPU_REPLACE);
        C3D_DepthTest(true,GPU_ALWAYS,q[11]|(q[12]?GPU_WRITE_DEPTH:0));C3D_AlphaTest(false,GPU_ALWAYS,0);C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_ONE,GPU_ZERO,GPU_ONE,GPU_ZERO);
        vertex_base(0);C3D_DrawArrays(GPU_TRIANGLES,vertex_count,6);
        if(stereo_active){C3D_SetViewport(0,(400-q[15])/2,240,q[15]);C3D_DrawArrays(GPU_TRIANGLES,vertex_count,6);screen_viewport(q[15]);++draw_count;render_vertex_count+=6;}
        vertex_count+=6;render_vertex_count+=6;++draw_count;
    }
}
void mp_renderer_counts(unsigned*v,unsigned*d){*v=render_vertex_count;*d=draw_count;}
/* The last finished frame's draws, from any thread, without waiting for the
 * worker. Measured on a New 3DS, 2D slows down at 3/5 of 3D's draws. */
unsigned mp_native_frame_draws(void){return __atomic_load_n(&frame_draws,__ATOMIC_RELAXED);}
/* Pause pictures (pause_shot.c): one eye of the last frame drawn in 3D, as
 * 400x240 RGBA8 readback words (efb_rgb565.h's layout) in linear memory.
 * Call between frames, inside FrameBegin/FrameEnd; 0 if it was not 3D.
 * The copy is only queued: read it after another FrameBegin has waited for
 * it, and invalidate the cache again then. */
unsigned mp_renderer_read_eye(unsigned eye,u32*out){
    if(!stereo_active||!stereo_target||eye>1)return 0;
    C3D_SyncDisplayTransfer((u32*)stereo_target->frameBuf.colorBuf+eye*240*400,GX_BUFFER_DIM(240,400),out,GX_BUFFER_DIM(240,400),0);
    GSPGPU_InvalidateDataCache(out,240*400*4);return 1;
}
void mp_renderer_exit(void){texture_warm_exit();still_exit();C3D_Fini();for(unsigned i=0;i<EFB_SLOTS;++i)if(efb_textures[i].texture.tex.data)C3D_TexDelete(&efb_textures[i].texture.tex);if(efb_capture.data)C3D_TexDelete(&efb_capture);for(unsigned i=0;i<NATIVE_GEOMETRY_ENTRIES;++i)native_geometry_free(&native_geometry[i]);for(unsigned i=0;i<texture_count;++i)C3D_TexDelete(&textures[i].tex);linearFree(efb_pixels);linearFree(indices);linearFree(vertices);linearFree(layer_uv);linearFree(tm_uv);shaderProgramFree(&point_program);shaderProgramFree(&program);shaderProgramFree(&dual_program);shaderProgramFree(&stereo_program);shaderProgramFree(&stereo_point_program);shaderProgramFree(&stereo_dual_program);DVLB_Free(dvlb);DVLB_Free(dual_dvlb);DVLB_Free(stereo_dvlb);DVLB_Free(stereo_dual_dvlb);for(unsigned i=0;i<6;++i)shaderProgramFree(&clamped_program[i]);for(unsigned i=0;i<4;++i)DVLB_Free(clamped_dvlb[i]);}
