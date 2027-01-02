#include <dolphin/gx.h>
#include <dolphin/mtx.h>
#include <sysdolphin/baselib/debug.h>
#include <string.h>
#include <math.h>
#include "native.h"
volatile unsigned shade_legacy_clamp;
#define MP_SHADE_DEFERRED_CLAMPS (!shade_legacy_clamp)
#include "gx_shade.h"
#if defined(MP_CLAMPED_SHADE_TEST) || defined(MP_CLAMPED_SHADE)
#include "clamped_shade.h"
#endif
#include "gpu_vertex.h"
extern int mp_be_memcmp_block(const void*,const void*,size_t);
#define MP_BOUNDS_KEY_COMPARE mp_be_memcmp_block
#include "geometry_bounds.h"
#include "vertex_decode.h"
#include "flat_quads.h"
#include "primitive_expand.h"
#include "layered_material.h"
#include "shield_material.h"
#include "cursor_material.h"
#include "mask_material.h"
#include "overlay_material.h"
#include "decal_material.h"
#include "stereo_config.h"
#include "draw_flags.h"
/* Every GX entry point below is the replay implementation (gxr_<name>).
 * gx_fifo.c defines the public functions: on the translator thread these
 * run in FIFO order; without a translator they are called directly. */
#define GX_FIFO_RENAME
#include "gx_fifo_ops.h"
extern unsigned mp_gx_async,mp_gx_list_uncached;
volatile unsigned mp_gx_texgen_raw_disable; /* Development comparison. */
/* Stereo slider seen by this frame's culling, set in FIFO order. */
unsigned mp_gx_stereo_depth;
/* Constant-size matrix/color copies can be inlined safely in BE8. Any
 * remaining library call is redirected by the object converter. */
#undef memcpy
#undef memset
#define memcpy(d,s,n) __builtin_memcpy(d,s,n)
#define memset(d,c,n) __builtin_memset(d,c,n)
#ifdef MP_MATERIAL_PROGRAM_TEST
#include "material_program.h"
#endif

typedef MPGPUVertex RenderVertex;
typedef struct {u32 image,width,height,format,palette,palette_format,palette_count;
    u32 depth_test,depth_write,depth_func,blend,src,dst,cull,alpha_ref,color_mask,texture_rgb,texture_alpha,wrap_s,wrap_t,gpu,indices,index_count,geometry_id,scissor[4],points,point_size,point_offset,screen_width,layer,overlay,light;float convergence;} DrawState;
_Static_assert(sizeof(DrawState)==36*4,"GX draw bridge layout");
_Static_assert(__builtin_offsetof(DrawState,gpu)==20*4 && __builtin_offsetof(DrawState,indices)==21*4 &&
    __builtin_offsetof(DrawState,index_count)==22*4 && __builtin_offsetof(DrawState,geometry_id)==23*4 &&
    __builtin_offsetof(DrawState,layer)==32*4,"Owned draw pointer offsets");
extern void mp_platform_submit(const RenderVertex*,unsigned,const DrawState*);
typedef struct {GXCompCnt count;GXCompType type;u8 frac;} Format;
static GXAttrType descriptors[26];
static Format formats[8][26];
static const u8 *arrays[26];
static u8 strides[26];
static Mtx position_mtx[64],normal_mtx[64],texture_mtx[64];
static Mtx44 projection;
static GXProjectionType projection_type;
static unsigned ghost; /* MP_DRAW_GHOST bits */
static unsigned check_spent; /* ticks of checks in this frame */
#define GHOST_CHECKS(g) (((g)&(MP_DRAW_GHOST|MP_DRAW_GHOST_CHECK))==(MP_DRAW_GHOST_PREPARE|MP_DRAW_GHOST_CHECK))
static unsigned texture_mips; /* current camera's textures get generated mip chains */
static unsigned current_mtx;
static GXColor material[2]={{255,255,255,255},{255,255,255,255}},ambient[2];
static GXColor tev_color[4],konst_color[4];
static GXTexObj textures[8];
static GXTlutObj palettes[32];
static GXLightObj lights[8];
static DrawState draw={.depth_test=1,.depth_write=1,.depth_func=GX_LEQUAL,.alpha_ref=GX_ALWAYS|(GX_ALWAYS<<13),.scissor={0,0,640,480},.screen_width=320};
static unsigned active_texture=0,active_coord,texgens,num_chans,num_stages;
static unsigned left_capture;
static u32 tev_configuration[16][30];
static u32 material_serial=1;
/* Of the material_serial steps, those that only changed a colour register. */
static u32 color_serial;
/* Vertex formats, arrays and texture-coordinate generation. */
static u32 layout_serial;
#define MATERIAL_STORE(dst,value) do{if((dst)!=(value)){(dst)=(value);++material_serial;}}while(0)
static u32 texgen_configuration[8][5];
static u32 channel_configuration[6][6],alpha_configuration[5];
static u32 color_update=1,alpha_update=1,dither,dst_alpha,zcomp_location;
static float viewport[6];static u32 scissor[4];
static RenderVertex batch[384];static unsigned batch_count,batch_points,batch_lines;
static u16 batch_indices[1152];static unsigned batch_index_count;
static unsigned first,previous[2],primitive_count;
static GXPrimitive primitive;static GXVtxFmt vertex_format;
static unsigned remaining,vertex_bytes,fifo_size;static u8 fifo[512];
typedef struct {unsigned kind,offset,mode,type,count,stride;float scale;const u8*array;} VertexField;
#define VERTEX_FIELDS 6
static VertexField fields[VERTEX_FIELDS];
static unsigned field_count;
static unsigned layer_active,tint_active,layer_coord,layer_uv_attr,primary_uv_attr;
static VertexField layer_field;
static MPTextureLayer texture_layer;
static float batch_layer_uv[384][2];
static int reuse_list_state;
static unsigned texture_used_rgb,texture_used_alpha;
static unsigned raster_channels;
static int flat_shading;static float flat_color[4];
/* The current material's post-texture stages (overlay_material.h): their
 * constants, how many stages they take away from the per-vertex evaluation,
 * and whether the last remaining stage is evaluated for its alpha only. */
static uint32_t material_overlay,material_light;static unsigned overlay_stages,overlay_alpha;
volatile unsigned mp_gx_overlay_disable; /* Development comparison. */
static MPShadePlan shade_plan;
typedef struct {u32 stages,flat;GXColor material[2],colors[4],konst[4];float alpha[2];} ShadeKey;
typedef struct {u32 stamp,hash;ShadeKey key;u32 config[16][30];float flat_color[4];MPShadePlan plan;
#if defined(MP_CLAMPED_SHADE_TEST) || defined(MP_CLAMPED_SHADE)
    MPClampedPlan clamped;
#endif
} ShadeCache;
static ShadeCache shade_cache[256];
#ifdef MP_MATERIAL_PROGRAM_TEST
typedef struct {u32 program;ShadeKey key;} ShadeBindingKey;
typedef struct {u32 stamp,hash;ShadeBindingKey key;float flat_color[4];MPShadePlan plan;MPClampedPlan clamped;} ShadeBinding;
_Static_assert(sizeof(ShadeBindingKey)==60,"Packed material binding key");
static MPMaterialPrograms material_programs;
static ShadeBinding material_bindings[1024];
static unsigned material_bindings_reset;
volatile unsigned shade_program_disable=1;
unsigned shade_program_hits,shade_program_misses,shade_binding_hits,shade_binding_misses,shade_program_checks;
#endif
#if defined(MP_CLAMPED_SHADE_TEST) || defined(MP_CLAMPED_SHADE)
static MPClampedPlan clamped_plan;
#ifdef MP_RENDER_REWORK_TEST
static MPGeometryPlaneCache geometry_planes;
volatile unsigned geometry_planes_disable,geometry_planes_validate;
unsigned geometry_planes_checks;
static int geometry_outside(const MPGeometryBounds*b,const MPGPUUniforms*u,float strength,float convergence){
    if(geometry_planes_disable)return mp_bounds_outside_stereo(b,u,strength,convergence);
    int result=mp_bounds_outside_cached(&geometry_planes,b,u,strength,convergence);
#ifdef MP_RENDER_REWORK_TEST
    if(geometry_planes_validate){++geometry_planes_checks;
        if(result!=mp_bounds_outside_stereo(b,u,strength,convergence))HSD_Panic(__FILE__,__LINE__,"Cached clip planes disagree");}
#endif
    return result;
}
#else
/* Exact-key clipping reuse lost to the ordinary calculation in ARM tests.
 * Keep it available only for reproducing that development comparison. */
#define geometry_outside mp_bounds_outside_stereo
#endif

#ifdef MP_CLAMPED_SHADE_TEST
volatile unsigned shade_clamped_disable=1,shade_clamped_validate;
unsigned shade_clamped_checks;
#else
#define shade_clamped_disable 0
#endif
unsigned shade_clamped_hits,shade_clamped_vertices;
#endif
static unsigned shade_clock,shade_hits,shade_misses,shade_checks;
static volatile unsigned shade_validate;
static unsigned primitive_vertices[8];
static unsigned point_callers[16][2];
static volatile unsigned point_list[5];
static RenderVertex line_previous;
static unsigned expanded_points,expanded_lines;
static MPGPUUniforms gpu_uniforms;
static int gpu_shading;
/* Largest fallback list, retained for reading through the development
 * debugger. It identifies unsupported material algebra without logging in
 * the per-vertex loop. */
unsigned mp_fallback_vertex_count,mp_fallback_reason,mp_fallback_stages;
unsigned mp_fallback_tev[16][30];
unsigned char mp_fallback_colors[16],mp_fallback_konst[16];
float mp_fallback_alpha[2];
static unsigned gpu_reject_reason;
/* CPU-shaded vertices by reason: 1 GPU path off, 2 TEV has no linear plan,
 * 3 lit alpha, 4 lit vertex-colour material, 5 channel-1 vertex colours,
 * 6 more than 4 lights, 7 infinite spot light, 8 merged immediate. */
static unsigned fallback_vertices[9];
static unsigned gpu_black_lights;
extern unsigned gpu_light_selections;
unsigned gpu_light_selections;
static volatile unsigned gpu_disable;
volatile unsigned mp_gx_profile;
unsigned mp_gx_detail_ticks[3],mp_gx_detail_count[3];
static unsigned detail_sequence[3];
static u32 detail_begin(unsigned phase){return mp_gx_profile&&!(detail_sequence[phase]++&15)?mp_platform_ticks():0;}
static void detail_end(unsigned phase,u32 start){if(start){mp_gx_detail_ticks[phase]+=mp_platform_ticks()-start;++mp_gx_detail_count[phase];}}
static unsigned gpu_vertices;
/* Keep decoded GPU input across frames. The original list and every indexed
 * source byte range are compared before reuse, so morphing or reused heaps
 * cannot make this cache return stale geometry. Matrix palettes and lighting
 * remain live uniforms and are deliberately not baked into these vertices. */
typedef struct {
    VertexField fields[VERTEX_FIELDS];unsigned count,stride,flat,material_source,alpha_source;
    GXColor material;float flat_color[4];u32 texgen[5];Mtx texmatrix[2];unsigned raw_uv;
} GeometryKey;
typedef struct GeometryChunk {struct GeometryChunk*next;unsigned count,indices,bytes,id,points;MPGeometryBounds bounds;} GeometryChunk;
volatile unsigned mp_geometry_cull=1;
unsigned mp_geometry_cull_checks,mp_geometry_cull_draws,mp_geometry_cull_vertices;
/* verified: write clock when the copy last matched. untracked: outside the
 * page table, or seen changing without a tracked write; compare per epoch. */
typedef struct GeometrySource {struct GeometrySource*next;const u8*source;u8*copy;unsigned size,refs,epoch,changed,verified,untracked,used;const void*base;} GeometrySource;
typedef struct {
    const void*list;unsigned bytes,stamp,early_hint;GeometryKey key;
    GeometrySource*source[VERTEX_FIELDS+1];GeometryChunk*first,*last;
} GeometryCache;
#define GEOMETRY_SETS 256
#define GEOMETRY_WAYS 8
#define GEOMETRY_ENTRIES (GEOMETRY_SETS*GEOMETRY_WAYS)
static GeometryCache geometry_cache[GEOMETRY_ENTRIES],*geometry_record;
static GeometryCache*geometry_set(const void*list){unsigned p=(u32)list;return geometry_cache+(((p>>5)^(p>>14))&(GEOMETRY_SETS-1))*GEOMETRY_WAYS;}
static unsigned geometry_bytes,geometry_clock,geometry_hits,geometry_misses;
static GeometrySource*geometry_sources[1024];
static unsigned geometry_epoch=1;
unsigned geometry_source_compares,geometry_source_reuses,geometry_source_bytes;
/* Multiple meshes index overlapping parts of the same vertex array. Reuse
 * an already captured containing range, still comparing every source byte
 * after invalidation. A changed shared range invalidates all its users. */
volatile unsigned geometry_range_share=1;
static unsigned geometry_range_previous=1;
unsigned geometry_range_shares;
volatile unsigned geometry_key_block=1;
volatile unsigned geometry_source_compare_all;
static volatile unsigned geometry_block_compare=1,geometry_compare_validate;
unsigned geometry_compare_checks;
extern int mp_be_memcmp_block(const void*,const void*,size_t);
static int geometry_table_compare(const void*a,const void*b,unsigned n){
    return geometry_key_block?mp_be_memcmp_block(a,b,n):memcmp(a,b,n);
}
static unsigned source_bucket(const void*p){unsigned a=(u32)p;return((a>>4)^(a>>14))&1023;}
/* Write tracking replaces the former per-frame byte comparison of every
 * source. Hardware captures measured 1-6 ms/frame in that comparison. GX
 * reads main memory directly, so the original game must flush (DC*Range) any
 * array or list the CPU rewrites; DVD/ARAM transfers and heap allocations are
 * marked too. Each 4 KiB page records the write clock of its latest marking,
 * and a source is compared again only after one of its own pages changes.
 * A rolling full comparison remains as a backstop: a source found changing
 * without a tracked write makes its pages permanently compared per epoch. */
#define SOURCE_PAGE_SHIFT 12
#define SOURCE_PAGES 65536u /* Engine heap and image: 0x00000000-0x0FFFFFFF. */
static u32 source_page_stamp[SOURCE_PAGES];
static u8 source_page_volatile[SOURCE_PAGES];
static u32 source_write_clock=1,source_force_clock=1;
unsigned geometry_source_marks,geometry_untracked_changes,geometry_rolling_bytes;
/* Development check: compare every tracked-clean reuse as well and count
 * the writes tracking missed. Written through the debugger (BE8 word). */
volatile unsigned geometry_track_validate;
unsigned geometry_track_checks,geometry_track_misses;
static unsigned source_frame;
static int source_range_tracked(const void*p,unsigned n){u32 a=(u32)p;return n&&a+n>=a&&((a+n-1)>>SOURCE_PAGE_SHIFT)<SOURCE_PAGES;}
static void source_clock_advance(void){
    if(++source_write_clock)return;
    /* Clock wrap: restart all stamps and force one comparison of everything. */
    memset(source_page_stamp,0,sizeof(source_page_stamp));source_write_clock=source_force_clock=1;
    for(unsigned i=0;i<1024;++i)for(GeometrySource*s=geometry_sources[i];s;s=s->next)s->verified=0;
}
static void flush(void);
/* CPU stores to GX-visible memory: a pending immediate batch samples first. */
void mp_gx_source_write(const void*p,unsigned n){
    if(!n)return;
    flush();
    u32 a=(u32)p,end=a+n-1;if(end<a)end=0xffffffffu;
    ++geometry_source_marks;source_clock_advance();
    /* Untracked sources compare once per epoch, as before tracking. */
    if((end>>SOURCE_PAGE_SHIFT)>=SOURCE_PAGES)++geometry_epoch;
    u32 first=a>>SOURCE_PAGE_SHIFT,last=end>>SOURCE_PAGE_SHIFT;
    if(first>=SOURCE_PAGES)return;if(last>=SOURCE_PAGES)last=SOURCE_PAGES-1;
    for(u32 page=first;page<=last;++page)source_page_stamp[page]=source_write_clock;
}
/* Full invalidation (scene boundary): every source compares once more. */
void mp_gx_invalidate_sources(void){
    if(!++geometry_epoch){geometry_epoch=1;for(unsigned i=0;i<1024;++i)for(GeometrySource*s=geometry_sources[i];s;s=s->next)s->epoch=0;}
    source_clock_advance();source_force_clock=source_write_clock;
}
/* Compare only the part of a source inside pages marked since it was last
 * verified. Returns nonzero when those bytes differ from the retained copy. */
static int source_written_pages_differ(const GeometrySource*s){
    u32 a=(u32)s->source,end=a+s->size,first=a>>SOURCE_PAGE_SHIFT,last=(end-1)>>SOURCE_PAGE_SHIFT;
    for(u32 page=first;page<=last;++page){
        if(source_page_stamp[page]<=s->verified)continue;
        u32 run=page;while(run<last&&source_page_stamp[run+1]>s->verified)++run;
        u32 lo=page<<SOURCE_PAGE_SHIFT,hi=(run+1)<<SOURCE_PAGE_SHIFT;if(lo<a)lo=a;if(hi>end||!hi)hi=end;
        ++geometry_source_compares;geometry_source_bytes+=hi-lo;
        if(mp_be_memcmp_block(s->copy+(lo-a),(const u8*)lo,hi-lo))return 1;
        page=run;
    }
    return 0;
}
static int source_pages_volatile(const void*p,unsigned n){
    if(!source_range_tracked(p,n))return 1;
    u32 a=(u32)p,first=a>>SOURCE_PAGE_SHIFT,last=(a+n-1)>>SOURCE_PAGE_SHIFT;
    for(u32 page=first;page<=last;++page)if(source_page_volatile[page])return 1;
    return 0;
}
static void source_mark_volatile(const GeometrySource*s){
    if(!source_range_tracked(s->source,s->size))return;
    u32 a=(u32)s->source,first=a>>SOURCE_PAGE_SHIFT,last=(a+s->size-1)>>SOURCE_PAGE_SHIFT;
    for(u32 page=first;page<=last;++page)source_page_volatile[page]=1;
}
static void source_untracked_change(GeometrySource*s){
    s->changed=1;source_mark_volatile(s);
    if(geometry_untracked_changes++<8)
        OSReport("Untracked geometry source change at %08x, %u bytes; now compared per frame\n",(u32)s->source,s->size);
}
/* Called at the game's per-frame vertex-cache invalidation. The budget is a
 * few tens of microseconds; full coverage takes a few seconds. Only
 * sources drawn in the last two frames matter: an idle cache entry's memory
 * may be reused freely, and it is compared before any later reuse anyway. */
#define SOURCE_ROLLING_BUDGET 8192u
static unsigned source_rolling_bucket,source_rolling_index,source_rolling_offset;
static void source_rolling_verify(void){
    unsigned spent=0;++source_frame;
    for(unsigned visited=0;visited<1024&&spent<SOURCE_ROLLING_BUDGET;){
        GeometrySource*s=geometry_sources[source_rolling_bucket];
        for(unsigned i=0;s&&i<source_rolling_index;++i)s=s->next;
        if(!s){source_rolling_bucket=(source_rolling_bucket+1)&1023;source_rolling_index=source_rolling_offset=0;++visited;continue;}
        if(s->changed||s->untracked||source_frame-s->used>2||source_rolling_offset>=s->size){++source_rolling_index;source_rolling_offset=0;continue;}
        unsigned n=s->size-source_rolling_offset;if(n>SOURCE_ROLLING_BUDGET-spent)n=SOURCE_ROLLING_BUDGET-spent;
        spent+=n;
        if(!mp_be_memcmp_block(s->copy+source_rolling_offset,s->source+source_rolling_offset,n)){
            source_rolling_offset+=n;if(source_rolling_offset>=s->size){++source_rolling_index;source_rolling_offset=0;}
            continue;
        }
        /* A marked page means an ordinary tracked rewrite (such as heap
         * reuse) that the next lookup would detect as well. */
        int marked=s->verified<source_force_clock;
        u32 a=(u32)s->source,last=(a+s->size-1)>>SOURCE_PAGE_SHIFT;
        for(u32 page=a>>SOURCE_PAGE_SHIFT;page<=last&&!marked;++page)marked=source_page_stamp[page]>s->verified;
        if(marked)s->changed=1;else source_untracked_change(s);
        ++source_rolling_index;source_rolling_offset=0;
    }
    geometry_rolling_bytes+=spent;
}
static void source_release(GeometrySource*s){
    if(!s||--s->refs)return;
    GeometrySource**link=&geometry_sources[source_bucket(s->base)];
    while(*link!=s)link=&(*link)->next;*link=s->next;
    geometry_bytes-=sizeof(*s)+s->size+3;
    mp_platform_free(s->copy-((u32)s->source&3));mp_platform_free(s);
}
volatile unsigned geometry_source_grow=1;
unsigned geometry_source_growths;
static unsigned geometry_next_id;
/* Nonzero geometry IDs refer to immutable GeometryChunk payloads. Native
 * readers may borrow them until the retirement barrier below. Keep this
 * versioned contract so an old engine archive cannot enable zero-copy. */
const unsigned mp_geometry_borrow_contract=1;
extern void mp_platform_geometry_retire(void);
static volatile unsigned geometry_validate;
static unsigned geometry_checks;
static GeometryChunk*geometry_check;
static int geometry_checking;
static unsigned geometry_min[VERTEX_FIELDS],geometry_max[VERTEX_FIELDS];
static volatile unsigned geometry_budget=6*1024*1024;
#define GEOMETRY_BUDGET geometry_budget
/* Configured before the engine boots; lower-memory launch environments keep
 * the original cache ceiling. The cache remains bounded and allocation
 * failure retains the ordinary uncached rendering path. */
void mp_gx_configure_cache(unsigned bytes){geometry_budget=bytes>=12*1024*1024?12*1024*1024:6*1024*1024;}
static void geometry_clear(GeometryCache*e){
    for(unsigned i=0;i<VERTEX_FIELDS+1;++i)source_release(e->source[i]);
    if(e->first)mp_platform_geometry_retire();
    GeometryChunk*p=e->first;while(p){GeometryChunk*next=p->next;geometry_bytes-=p->bytes;mp_platform_free(p);p=next;}
    memset(e,0,sizeof(*e));
}
static void*geometry_alloc(unsigned bytes){
    if(bytes>GEOMETRY_BUDGET)return NULL;
    while(geometry_bytes+bytes>GEOMETRY_BUDGET){GeometryCache*old=NULL;
        for(unsigned i=0;i<GEOMETRY_ENTRIES;++i){GeometryCache*e=&geometry_cache[i];if(e!=geometry_record&&e->list&&(!old||e->stamp<old->stamp))old=e;}
        if(!old)return NULL;geometry_clear(old);
    }
    void*p=mp_platform_alloc(bytes);if(p)geometry_bytes+=bytes;return p;
}
static int source_compare_all(GeometrySource*s){
    s->changed=(geometry_block_compare?mp_be_memcmp_block(s->copy,s->source,s->size):memcmp(s->copy,s->source,s->size))!=0;s->epoch=geometry_epoch;
    if(geometry_compare_validate){
        int reference=memcmp(s->copy,s->source,s->size)!=0;
        int block=mp_be_memcmp_block(s->copy,s->source,s->size)!=0;
        if(reference!=block)HSD_Panic(__FILE__,__LINE__,"Block comparison differs from original byte comparison");
        ++geometry_compare_checks;
    }
    ++geometry_source_compares;geometry_source_bytes+=s->size;
    return !s->changed;
}
static int source_valid(GeometrySource*s){
    if(!s||s->changed)return !s;
    if(s->untracked||geometry_source_compare_all){
        s->used=source_frame;
        if(s->epoch!=geometry_epoch||geometry_source_compare_all)return source_compare_all(s);
        ++geometry_source_reuses;return 1;
    }
    s->used=source_frame;
    if(s->verified<source_force_clock){s->verified=source_write_clock;return source_compare_all(s);}
    if(s->verified!=source_write_clock){
        int differ=source_written_pages_differ(s);s->verified=source_write_clock;
        if(differ){s->changed=1;return 0;}
    }
    ++geometry_source_reuses;s->used=source_frame;
    if(geometry_track_validate){
        ++geometry_track_checks;
        if(mp_be_memcmp_block(s->copy,s->source,s->size)){++geometry_track_misses;source_untracked_change(s);return 0;}
    }
    return 1;
}
static GeometrySource*source_acquire(const void*base,const void*data,unsigned size){
    unsigned bucket=source_bucket(base);
    for(GeometrySource*s=geometry_sources[bucket];s;s=s->next)
        if(s->base==base&&(geometry_range_share?
           (u32)data>=(u32)s->source&&(u32)data-(u32)s->source<=s->size&&size<=s->size-((u32)data-(u32)s->source):
           s->source==data&&s->size==size)&&source_valid(s)){
            if(s->source!=data||s->size!=size)++geometry_range_shares;
            ++s->refs;return s;
        }
    /* Meshes often visit successively larger prefixes of the same array.
     * Grow a stable shared descriptor instead of retaining/checking every
     * smaller overlapping snapshot on every frame. Existing owners are safe
     * only after their old prefix has passed the usual content comparison.
     * Pin before allocation: cache-pressure eviction may release all owners. */
    if(geometry_range_share&&geometry_source_grow){
        GeometrySource*grow=NULL;
        for(GeometrySource*s=geometry_sources[bucket];s;s=s->next)
            if(s->base==base&&s->source==data&&s->size<size&&
               (!grow||s->size>grow->size)&&source_valid(s))grow=s;
        if(grow){
            ++grow->refs;
            u8*allocation=geometry_alloc(size+3);
            if(!allocation){source_release(grow);return NULL;}
            u8*copy=allocation+((u32)data&3);memcpy(copy,data,size);
            geometry_bytes-=grow->size+3;mp_platform_free(grow->copy-((u32)grow->source&3));
            grow->copy=copy;grow->size=size;grow->epoch=geometry_epoch;grow->verified=source_write_clock;
            grow->untracked=source_pages_volatile(data,size);
            ++geometry_source_growths;++geometry_range_shares;return grow;
        }
    }
    GeometrySource*s=geometry_alloc(sizeof(*s));if(!s)return NULL;
    u8*allocation=geometry_alloc(size+3);
    if(!allocation){geometry_bytes-=sizeof(*s);mp_platform_free(s);return NULL;}
    s->source=data;s->base=base;s->size=size;s->refs=1;s->epoch=geometry_epoch;s->changed=0;
    s->verified=source_write_clock;s->untracked=source_pages_volatile(data,size);s->used=source_frame;
    s->copy=allocation+((u32)data&3);memcpy(s->copy,data,size);
    s->next=geometry_sources[bucket];geometry_sources[bucket]=s;return s;
}
static void geometry_cancel(void){if(geometry_record){GeometryCache*e=geometry_record;geometry_record=NULL;geometry_clear(e);}}
static void geometry_capture(const RenderVertex*v,unsigned count,const u16*indices,unsigned n){
    if(geometry_checking){GeometryChunk*c=geometry_check;
        if(!c||count!=c->count||n!=c->indices||batch_points!=c->points||memcmp(v,c+1,count*sizeof(*v))||memcmp(indices,(u8*)(c+1)+count*sizeof(*v),n*sizeof(*indices)))
            HSD_Panic(__FILE__,__LINE__,"Cached geometry differs from fresh GX decoding");
        geometry_check=c->next;++geometry_checks;
    }
    if(!geometry_record)return;
    unsigned bytes=sizeof(GeometryChunk)+count*sizeof(*v)+n*sizeof(*indices);
    GeometryChunk*p=geometry_alloc(bytes);if(!p){geometry_cancel();return;}
    p->next=NULL;p->count=count;p->indices=n;p->bytes=bytes;p->points=batch_points;p->id=++geometry_next_id;if(!p->id)p->id=++geometry_next_id;
    mp_bounds_build(&p->bounds,v,count);
    memcpy(p+1,v,count*sizeof(*v));memcpy((u8*)(p+1)+count*sizeof(*v),indices,n*sizeof(*indices));
    if(geometry_record->last)geometry_record->last->next=p;else geometry_record->first=p;geometry_record->last=p;
}
/* HSD animates texture coordinates through texgen matrices (TObj SRT) and
 * builds environment maps from normals with camera-dependent matrices. Baking
 * either into decoded vertices changed the geometry cache key every frame, so
 * those lists were decoded again each frame (Rainbow Cruise: ~20 lists and
 * ~3800 vertices per frame). Keep raw attributes in cached geometry instead
 * and let the renderer evaluate the same texgen per draw (texture_coord). */
static unsigned texgen_raw;
static unsigned texgen_renderer(unsigned coord,MPGPUUniforms*u){
    const u32*gen=texgen_configuration[coord&7];unsigned source;
    if(gen[1]>=GX_TG_TEX0&&gen[1]<=GX_TG_TEX7)source=0;else if(gen[1]==GX_TG_NRM)source=1;else if(gen[1]==GX_TG_POS)source=2;else return 0;
    if(gen[0]!=GX_TG_MTX2x4&&gen[0]!=GX_TG_MTX3x4)return 0;
    unsigned matrix=gen[2]!=GX_IDENTITY&&gen[2]/3<64,post=gen[4]!=GX_PTIDENTITY&&gen[4]/3<64;
    /* Without a matrix the key has no per-frame state: CPU texgen caches. */
    if(!matrix&&!post)return 0;
    memset(u->texgen_matrix,0,sizeof(u->texgen_matrix));
    if(matrix)memcpy(u->texgen_matrix,gen[2]<30?position_mtx[gen[2]/3]:texture_mtx[gen[2]/3],gen[0]==GX_TG_MTX2x4?32:sizeof(Mtx));
    else for(unsigned k=0;k<3;++k)u->texgen_matrix[k][k]=1;
    if(post)memcpy(u->texgen_post,texture_mtx[gen[4]/3],sizeof(Mtx));
    return MP_TEXGEN_ENABLED|source|(gen[0]==GX_TG_MTX3x4?MP_TEXGEN_3X4:0)|(gen[3]?MP_TEXGEN_NORMALIZE:0)|(post?MP_TEXGEN_POST:0)|(matrix?0:64u);
}
static void geometry_key(GeometryKey*k){
    memset(k,0,sizeof(*k));memcpy(k->fields,fields,field_count*sizeof(*fields));k->count=field_count;k->stride=vertex_bytes;
    /* Vertex colors come from the source array. Register material colors and
     * source selection are live GPU constants, including animated alpha. */
    u32*g=texgen_configuration[active_coord&7];memcpy(k->texgen,g,20);
    /* Raw coordinates do not depend on the (animated) matrix itself. */
    k->raw_uv=texgen_raw;
    if(texgen_raw)return;
    if(g[2]!=GX_IDENTITY&&g[2]/3<64)memcpy(k->texmatrix[0],g[2]<30?position_mtx[g[2]/3]:texture_mtx[g[2]/3],g[0]==GX_TG_MTX2x4?32:sizeof(Mtx));
    if(g[4]!=GX_PTIDENTITY&&g[4]/3<64)memcpy(k->texmatrix[1],texture_mtx[g[4]/3],sizeof(Mtx));
}
static unsigned geometry_miss_reason[5];
static GeometryCache*geometry_find(const void*list,unsigned bytes,const GeometryKey*k){
    ++geometry_clock;
    GeometryCache*set=geometry_set(list);
    for(unsigned i=0;i<GEOMETRY_WAYS;++i){GeometryCache*e=&set[i];
        if(e->list!=list||e->bytes!=bytes||geometry_table_compare(&e->key,k,sizeof(*k)))continue;
        int valid=1;for(unsigned j=0;j<VERTEX_FIELDS+1;++j)if(!source_valid(e->source[j])){valid=0;break;}
        if(valid){e->stamp=geometry_clock;++geometry_hits;return e;}geometry_clear(e);
    }
    ++geometry_misses;
    /* Which key part changed for a list already cached: steady per-frame
     * misses here mean per-frame state is leaking into the key. */
    for(unsigned i=0;i<GEOMETRY_WAYS;++i){GeometryCache*e=&set[i];
        if(e->list!=list||e->bytes!=bytes)continue;
        ++geometry_miss_reason[memcmp(e->key.fields,k->fields,sizeof(k->fields))?0:memcmp(e->key.texgen,k->texgen,sizeof(k->texgen))?1:
            memcmp(e->key.texmatrix[0],k->texmatrix[0],sizeof(Mtx))?2:memcmp(e->key.texmatrix[1],k->texmatrix[1],sizeof(Mtx))?3:4];
        break;
    }
    return NULL;
}
static void geometry_start(const void*list,unsigned bytes,const GeometryKey*k){
    GeometryCache*e=NULL,*set=geometry_set(list);
    for(unsigned i=0;i<GEOMETRY_WAYS;++i)if(!set[i].list){e=&set[i];break;}
    if(!e){e=set;for(unsigned i=1;i<GEOMETRY_WAYS;++i)if(set[i].stamp<e->stamp)e=&set[i];geometry_clear(e);}
    e->list=list;e->bytes=bytes;e->stamp=geometry_clock;e->key=*k;
    geometry_record=e;for(unsigned i=0;i<VERTEX_FIELDS;++i){geometry_min[i]=~0u;geometry_max[i]=0;}
}
static void geometry_finish(void){
    GeometryCache*e=geometry_record;if(!e)return;
    if(!e->first){geometry_cancel();return;}
    for(unsigned i=0;i<=field_count;++i){
        if(i&&geometry_min[i-1]==~0u)continue;
        /* Capture array prefixes so different mesh index windows can share
         * a containing snapshot. Every byte is inside the source array up
         * to an actually referenced element; no allocation boundary is
         * rounded outward. Unused changing bytes only cause safe eviction. */
        unsigned begin=i&&!geometry_range_share?geometry_min[i-1]:0;
        const void*data=i?fields[i-1].array+begin:e->list;
        unsigned n=i?geometry_max[i-1]-begin:e->bytes;
        if(!n)continue;e->source[i]=source_acquire(i?fields[i-1].array:e->list,data,n);
        if(!e->source[i]){geometry_cancel();return;}
    }
    geometry_record=NULL;
}
static unsigned flat_vertices,affine_vertices,slow_vertices;
static u32 profile_lists,profile_submit,profile_copy,profile_begin,profile_vertices;
static unsigned profile_begin_sequence,profile_bytes_sequence;
extern unsigned mp_gx_merged_primitives,mp_gx_merge_batches;
/* A tick read is a kernel call plus 64-bit division, several per draw. Time
 * one list/submission in PROFILE_PERIOD and scale the reported totals. */
#define PROFILE_PERIOD 8u
static unsigned profile_list_sequence,profile_submit_sequence;
extern u32 mp_profile_audio;
static GXFifoObj fifo_object;static GXDrawDoneCallback done_callback;
static u32 misc[8],line_width=6,point_size=6,line_offset,point_offset,tex_offsets[8][2],indirect[16][9],ind_order[4][2],ind_scale[4][2],ind_count;
static float ind_matrix[12][2][3];static s8 ind_exponent[12];static u32 swap_table[4][4],clamp_mode[4];
static GXColorS10 color_s10[4];static u32 pixel_format,depth_format,field_mode,half_aspect,ztexture[3];
static struct{GXFogType type;float start,end,near,far;GXColor color;GXBool range;u16 center;GXFogAdjTable table;}fog;
static struct{u16 src[4],dst[2];float scale;GXColor color;u32 depth,clamp,gamma;u8 samples[12][2],filter[7];}copy;
static struct{u16 src[4],width,height;GXTexFmt format;GXBool mip;}tex_copy;
#define MODE(tv,filter) {tv,640,480,480,40,0,640,480,1,0,0,{{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6}},filter}
GXRenderModeObj GXNtsc480IntDf={0,640,480,480,40,0,640,480,1,0,0,{{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6}},{8,8,10,12,10,8,8}};
GXRenderModeObj GXNtsc480Int={0,640,480,480,40,0,640,480,1,0,0,{{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6}},{0,0,21,22,21,0,0}};
GXRenderModeObj GXNtsc480Prog={2,640,480,480,40,0,640,480,0,0,0,{{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6}},{0,0,21,22,21,0,0}};

static unsigned short_be(const u8*p){return (p[0]<<8)|p[1];}
GXFifoObj*GXInit(void*base,u32 size){memset(&fifo_object,0,sizeof(fifo_object));for(unsigned i=0;i<64;++i){memset(position_mtx[i],0,sizeof(Mtx));position_mtx[i][0][0]=position_mtx[i][1][1]=position_mtx[i][2][2]=1;}copy.src[2]=640;copy.src[3]=480;copy.scale=1;return &fifo_object;}
void GXSetMisc(GXMiscToken t,u32 value){if(t<8)misc[t]=value;}
void GXInvalidateVtxCache(void){
    /* Switch only at the frame's original GX invalidation point, for a
     * controlled same-encounter comparison through the development debugger. */
    if(geometry_range_previous!=!!geometry_range_share){
        geometry_cancel();for(unsigned i=0;i<GEOMETRY_ENTRIES;++i)geometry_clear(&geometry_cache[i]);
        geometry_range_previous=!!geometry_range_share;
    }
    /* Only untracked sources follow this per-frame epoch; tracked sources
     * compare after a marked write to their own pages. */
    if(!++geometry_epoch){geometry_epoch=1;for(unsigned i=0;i<1024;++i)for(GeometrySource*s=geometry_sources[i];s;s=s->next)s->epoch=0;}
    source_rolling_verify();
}
void GXInvalidateTexAll(void){extern void mp_platform_texture_invalidate(void);flush();mp_platform_texture_invalidate();}
/* Frame setup itself does not change image data. CPU cache-visibility calls
 * and framebuffer copies track the writes before textures are reused. */
void mp_gx_frame_texture_visibility(void){extern void mp_platform_frame_texture_visibility(void);mp_platform_frame_texture_visibility();}
void GXSetTevClampMode(int a,int b){if((unsigned)a<4)clamp_mode[a]=b;}
void GXSetLineWidth(u8 w,GXTexOffset x){line_width=w;line_offset=x;}
void GXSetPointSize(u8 w,GXTexOffset x){point_size=w;point_offset=x;}
void GXEnableTexOffsets(GXTexCoordID id,u8 a,u8 b){if(id<8){tex_offsets[id][0]=a;tex_offsets[id][1]=b;}}
u32 GXGetTexBufferSize(u16 w,u16 h,u32 fmt,u8 mip,u8 lod){unsigned bw=4,bh=4,bytes=32,total=0;if(fmt==0||fmt==8||fmt==14){bw=bh=8;}else if(fmt==1||fmt==2||fmt==9)bw=8;else if(fmt==6||fmt==0x16)bytes=64;do{total+=((w+bw-1)/bw)*((h+bh-1)/bh)*bytes;if(!mip||!lod--||(w==1&&h==1))break;w=w>1?w/2:1;h=h>1?h/2:1;}while(1);return total;}
u16 GXGetTexObjWidth(const GXTexObj*o){return o->dummy[1]>>16;}u16 GXGetTexObjHeight(const GXTexObj*o){return o->dummy[1];}GXTexFmt GXGetTexObjFmt(const GXTexObj*o){return o->dummy[2];}
void GXGetViewportv(float*out){memcpy(out,viewport,sizeof(viewport));}
void GXProject(float x,float y,float z,float m[3][4],float*p,float*v,float*sx,float*sy,float*sz){float ex=m[0][0]*x+m[0][1]*y+m[0][2]*z+m[0][3],ey=m[1][0]*x+m[1][1]*y+m[1][2]*z+m[1][3],ez=m[2][0]*x+m[2][1]*y+m[2][2]*z+m[2][3];float w=p[0]==GX_PERSPECTIVE?-ez:1;float px=p[1]*ex+p[2]*(p[0]==GX_PERSPECTIVE?ez:1),py=p[3]*ey+p[4]*(p[0]==GX_PERSPECTIVE?ez:1);*sx=v[0]+v[2]*(px/w+1)*.5f;*sy=v[1]+v[3]*(1-py/w)*.5f;*sz=v[5]+(p[5]*ez+p[6])/w*(v[5]-v[4]);}
void GXSetTevColorS10(GXTevRegID id,GXColorS10 c){color_s10[id&3]=c;GXColor v={c.r,c.g,c.b,c.a};if(memcmp(&tev_color[id&3],&v,sizeof(v))){tev_color[id&3]=v;++material_serial;++color_serial;}}
void GXSetTevSwapModeTable(GXTevSwapSel id,GXTevColorChan r,GXTevColorChan g,GXTevColorChan b,GXTevColorChan a){u32*t=swap_table[id&3];t[0]=r;t[1]=g;t[2]=b;t[3]=a;}
void GXSetNumIndStages(u8 n){MATERIAL_STORE(ind_count,n);}void GXSetTevDirect(GXTevStageID s){memset(indirect[s&15],0,sizeof(indirect[0]));}
void GXSetIndTexOrder(GXIndTexStageID id,GXTexCoordID coord,GXTexMapID map){ind_order[id&3][0]=coord;ind_order[id&3][1]=map;}
void GXSetIndTexCoordScale(GXIndTexStageID id,GXIndTexScale s,GXIndTexScale t){ind_scale[id&3][0]=s;ind_scale[id&3][1]=t;}
void GXSetIndTexMtx(GXIndTexMtxID id,float m[2][3],s8 e){if(id<12){memcpy(ind_matrix[id],m,24);ind_exponent[id]=e;}}
void GXSetTevIndirect(GXTevStageID s,GXIndTexStageID id,GXIndTexFormat f,GXIndTexBiasSel b,GXIndTexMtxID m,GXIndTexWrap ws,GXIndTexWrap wt,GXBool add,GXBool lod,GXIndTexAlphaSel a){u32*v=indirect[s&15];v[0]=id;v[1]=f;v[2]=b;v[3]=m;v[4]=ws;v[5]=wt;v[6]=add;v[7]=lod;v[8]=a;}
void GXSetFog(GXFogType t,float s,float e,float n,float f,GXColor c){fog.type=t;fog.start=s;fog.end=e;fog.near=n;fog.far=f;fog.color=c;}
void GXInitFogAdjTable(GXFogAdjTable*t,u16 w,float p[4][4]){float side=p[3][3]==0?1/p[0][0]:0;for(int i=0;i<10;++i){float x=(i+1)*32.f/(w*.5f);t->r[i]=256*sqrtf(1+x*x*side*side);}}
void GXSetFogRangeAdj(GXBool b,u16 c,GXFogAdjTable*t){fog.range=b;fog.center=c;if(t)fog.table=*t;}
void GXSetPixelFmt(GXPixelFmt p,GXZFmt16 z){pixel_format=p;depth_format=z;}
void GXSetFieldMode(GXBool f,GXBool a){field_mode=f;half_aspect=a;}
void GXSetZTexture(GXZTexOp o,GXTexFmt f,u32 b){ztexture[0]=o;ztexture[1]=f;ztexture[2]=b;}
void GXSetDispCopySrc(u16 x,u16 y,u16 w,u16 h){copy.src[0]=x;copy.src[1]=y;copy.src[2]=w;copy.src[3]=h;}
void GXSetDispCopyDst(u16 w,u16 h){copy.dst[0]=w;copy.dst[1]=h;}
u32 GXSetDispCopyYScale(float s){copy.scale=s;return(unsigned)((copy.src[3]-1)*s)+1;}
void GXSetCopyClear(GXColor c,u32 z){copy.color=c;copy.depth=z;}
void GXSetCopyClamp(GXFBClamp c){copy.clamp=c;}void GXSetDispCopyGamma(GXGamma g){copy.gamma=g;}
void GXSetCopyFilter(GXBool aa,const u8 p[12][2],GXBool vf,const u8 f[7]){if(p)memcpy(copy.samples,p,24);if(f)memcpy(copy.filter,f,7);}
void GXSetTexCopySrc(u16 x,u16 y,u16 w,u16 h){tex_copy.src[0]=x;tex_copy.src[1]=y;tex_copy.src[2]=w;tex_copy.src[3]=h;}
void GXSetTexCopyDst(u16 w,u16 h,GXTexFmt fmt,GXBool mip){tex_copy.width=w;tex_copy.height=h;tex_copy.format=fmt;tex_copy.mip=mip;}
static void flush(void);
void GXCopyDisp(void*dest,GXBool clear){flush();/* Native render target is presented by the retrace adapter. */}
/* How the next texture copies are consumed: set around the few callers whose
 * destination is read by the CPU (1), composited by coverage (2) or drawn in
 * the scene as a picture of it (4). */
static u32 copy_mode;
void mp_gx_copy_mode(u32 mode){copy_mode=mode;}
static void copy_texture(void*dest,GXBool clear,unsigned texture_only){
    extern void mp_platform_efb_copy(const u32*);
    u32 profile_start=mp_platform_ticks();flush();
    /* [13] consumer: 0 texture (GPU-resident when possible), 1 texture this
     * frame, 2 clear only, 4 CPU readback. [14] bit 0: the EFB has alpha
     * (otherwise copies read alpha as 255); bit 1: alpha is the coverage of
     * geometry drawn since the region's last depth clear; bit 2: a picture,
     * averaged when it is reduced. [15] display width
     * of the issuing camera: how its GX columns map onto the screen. */
    /* A picture keeps the original's 4:3 view, which the game computes its
     * rectangle in: the middle 320 columns of the widened screen. */
    u32 request[]={(u32)dest,tex_copy.src[0],tex_copy.src[1],tex_copy.src[2],tex_copy.src[3],tex_copy.width,tex_copy.height,tex_copy.format,clear,
        (copy.color.r<<24)|(copy.color.g<<16)|(copy.color.b<<8)|copy.color.a,copy.depth,(color_update?7:0)|(alpha_update?8:0),draw.depth_write,
        texture_only?texture_only:(copy_mode&1)?4:0,(pixel_format==GX_PF_RGBA6_Z24?1:0)|((copy_mode&2)?2:0)|(copy_mode&4),(copy_mode&4)?320:draw.screen_width};
    mp_platform_efb_copy(request);profile_copy+=mp_platform_ticks()-profile_start;
}
GXDrawDoneCallback GXSetDrawDoneCallback(GXDrawDoneCallback cb){GXDrawDoneCallback old=done_callback;done_callback=cb;return old;}
void GXWaitDrawDone(void){flush();}
void GXSetDrawDone(void){
    static unsigned frames;flush();check_spent=0;
    if(++frames%60==0){
        OSReport("Vertex shading GPU=%u flat=%u affine=%u fallback=%u\n",gpu_vertices,flat_vertices,affine_vertices,slow_vertices);
        OSReport("Geometry cache hits=%u misses=%u checks=%u bytes=%u\n",geometry_hits,geometry_misses,geometry_checks,geometry_bytes);
        OSReport("Geometry miss reasons fields=%u texgen=%u matrix=%u post=%u other=%u\n",geometry_miss_reason[0],geometry_miss_reason[1],geometry_miss_reason[2],geometry_miss_reason[3],geometry_miss_reason[4]);
        OSReport("Geometry sources compares=%u reuses=%u bytes=%u shared ranges=%u\n",geometry_source_compares,geometry_source_reuses,geometry_source_bytes,geometry_range_shares);
        OSReport("Geometry source writes=%u rolling bytes=%u untracked changes=%u\n",geometry_source_marks,geometry_rolling_bytes,geometry_untracked_changes);
        if(geometry_track_validate)OSReport("Geometry tracking validation checks=%u misses=%u\n",geometry_track_checks,geometry_track_misses);
        OSReport("Shared geometry snapshot growths=%u\n",geometry_source_growths);
        OSReport("Off-screen geometry checks=%u skipped draws=%u vertices=%u\n",mp_geometry_cull_checks,mp_geometry_cull_draws,mp_geometry_cull_vertices);
        extern unsigned geometry_early_attempts,geometry_early_rejected,gpu_clamped_draws,gpu_clamped_vertices;
        OSReport("Early visibility attempts=%u rejected=%u\n",geometry_early_attempts,geometry_early_rejected);
#ifdef MP_RENDER_REWORK_TEST
        OSReport("Development clip cache hits=%u misses=%u\n",geometry_planes.hits,geometry_planes.misses);
#endif
        OSReport("GPU clamped materials draws=%u decoded-vertices=%u\n",gpu_clamped_draws,gpu_clamped_vertices);
        {static u32 audio_previous;u32 audio=mp_profile_audio;
        OSReport("Profile/60 frames list=%u submit=%u copy=%u audio=%u ticks\n",profile_lists,profile_submit,profile_copy,audio-audio_previous);audio_previous=audio;}
        {extern unsigned material_color_hits;static unsigned colour0;
        OSReport("Primitive setup/60 frames GXBegin=%u immediate-vertices=%u ticks; colour-only material updates=%u\n",profile_begin,profile_vertices,material_color_hits-colour0);
        colour0=material_color_hits;profile_begin=profile_vertices=0;}
        OSReport("Material cache hits=%u misses=%u checks=%u\n",shade_hits,shade_misses,shade_checks);
        {static unsigned merged0,batches0;OSReport("Immediate primitives merged=%u into batches=%u\n",mp_gx_merged_primitives-merged0,mp_gx_merge_batches-batches0);merged0=mp_gx_merged_primitives;batches0=mp_gx_merge_batches;}
        {extern unsigned mp_gx_textured_draws,mp_gx_mipmapped_draws,mp_gx_mipmapped_levels;static unsigned t0,m0,l0;
            OSReport("Textured draws=%u mipmapped=%u (mean max LOD %.1f)\n",mp_gx_textured_draws-t0,mp_gx_mipmapped_draws-m0,
                mp_gx_mipmapped_draws!=m0?(double)(mp_gx_mipmapped_levels-l0)/(mp_gx_mipmapped_draws-m0):0.0);
            t0=mp_gx_textured_draws;m0=mp_gx_mipmapped_draws;l0=mp_gx_mipmapped_levels;}
        {extern unsigned material_fast_hits,material_fast_compares,material_fast_misses;
        OSReport("Material fast path hits=%u compares=%u misses=%u\n",material_fast_hits,material_fast_compares,material_fast_misses);}
        {extern volatile unsigned material_fast_validate;extern unsigned material_fast_checks;
        if(material_fast_validate)OSReport("Material fast path validations=%u\n",material_fast_checks);}
#if defined(MP_CLAMPED_SHADE_TEST) || defined(MP_CLAMPED_SHADE)
        OSReport("Compiled materials selections=%u vertices=%u\n",shade_clamped_hits,shade_clamped_vertices);
#endif
        OSReport("CPU shading/60 frames vertices: off=%u no-plan=%u lit-alpha=%u lit-vertex-colour=%u colour1-vertex=%u lights>4=%u spot=%u merged=%u; black lights skipped=%u; light selections (>4 lights)=%u\n",
            fallback_vertices[1],fallback_vertices[2],fallback_vertices[3],fallback_vertices[4],fallback_vertices[5],fallback_vertices[6],fallback_vertices[7],fallback_vertices[8],gpu_black_lights,gpu_light_selections);
        memset(fallback_vertices,0,sizeof(fallback_vertices));gpu_black_lights=gpu_light_selections=0;
        profile_lists=profile_submit=profile_copy=0;
    }
    /* The draw-done callback and platform frame are issued by gx_fifo.c:
     * the callback belongs to the engine thread, the frame to this one. */
    gpu_vertices=flat_vertices=affine_vertices=slow_vertices=0;
}
void GXCopyTex(void*dest,GXBool clear){copy_texture(dest,clear,0);}
void mp_gx_copy_texture_only(void*dest,int clear){copy_texture(dest,clear,1);}
void mp_gx_copy_clear_only(void*dest,int clear){copy_texture(dest,clear,2);}
void GXDrawDone(void){GXSetDrawDone();}
static unsigned word_be(const u8*p){return(p[0]<<24)|(p[1]<<16)|(p[2]<<8)|p[3];}
static unsigned component_size(GXCompType t){return(t==GX_U8||t==GX_S8)?1:(t==GX_U16||t==GX_S16)?2:4;}
static unsigned component_count(unsigned a,Format f){if(a==GX_VA_POS)return f.count==GX_POS_XY?2:3;if(a==GX_VA_NRM)return f.count==GX_NRM_XYZ?3:9;return f.count==GX_TEX_S?1:2;}
static unsigned direct_size(unsigned a,Format f){if(a<GX_VA_POS)return 1;if(a==GX_VA_CLR0||a==GX_VA_CLR1){unsigned sz[]={2,3,4,2,3,4};return f.type<6?sz[f.type]:4;}return component_count(a,f)*component_size(f.type);}
static float scalar(const u8*p,GXCompType t,unsigned frac){switch(t){case GX_U8:return p[0]/(float)(1u<<frac);case GX_S8:return(s8)p[0]/(float)(1u<<frac);case GX_U16:return short_be(p)/(float)(1u<<frac);case GX_S16:return(s16)short_be(p)/(float)(1u<<frac);default:{union{u32 u;float f;}v={word_be(p)};return v.f;}}}
static GXColor rgba(const u8*p,GXCompType t){unsigned x;switch(t){case GX_RGB565:x=short_be(p);return(GXColor){((x>>11)&31)*255/31,((x>>5)&63)*255/63,(x&31)*255/31,255};case GX_RGB8:case GX_RGBX8:return(GXColor){p[0],p[1],p[2],255};case GX_RGBA4:x=short_be(p);return(GXColor){((x>>12)&15)*17,((x>>8)&15)*17,((x>>4)&15)*17,(x&15)*17};case GX_RGBA6:x=(p[0]<<16)|(p[1]<<8)|p[2];return(GXColor){((x>>18)&63)*255/63,((x>>12)&63)*255/63,((x>>6)&63)*255/63,(x&63)*255/63};default:return(GXColor){p[0],p[1],p[2],p[3]};}}
/* The complete draw for the current GX state, without its index range. */
static void resolve_draw(DrawState*d,unsigned points){
    *d=draw;
    GXTexObj*t=&textures[active_texture&7];d->image=texgens&&(texture_used_rgb||texture_used_alpha)?t->dummy[0]:0;d->width=t->dummy[1]>>16;d->height=t->dummy[1]&65535;d->format=t->dummy[2];
    GXTlutObj*p=&palettes[t->dummy[4]&31];d->palette=p->dummy[0];d->palette_format=p->dummy[1];d->palette_count=p->dummy[2];d->color_mask=(color_update?7:0)|(alpha_update&&pixel_format==GX_PF_RGBA6_Z24?8:0);
    /* TLUT changes cannot affect a direct-color texture. Including an
     * unrelated palette in its cache key creates redundant conversions. */
    if(d->format<GX_TF_C4||d->format>GX_TF_C14X2)d->palette=d->palette_format=d->palette_count=0;
    d->texture_rgb=texture_used_rgb;d->texture_alpha=texture_used_alpha;d->wrap_s=t->dummy[3]>>16;d->wrap_t=(t->dummy[3]>>8)&255;d->indices=d->index_count=d->geometry_id=0;
    /* wrap_t bits 8-11: mip levels below the base (GXInitTexObjLOD maximum
     * LOD of a mipmapped object); bit 12: linear filtering between levels. */
    if(t->dummy[3]&255){float hi;memcpy(&hi,&t->dummy[7],4);unsigned min=t->dummy[5]>>16;
        if(hi>=1)d->wrap_t|=((hi>=15?15u:(unsigned)hi)<<8)|((min==GX_NEAR_MIP_LIN||min==GX_LIN_MIP_LIN)<<12);}
    /* bit 13: drawn by the world or stage-background camera. Only those
     * textures get generated mip chains; HUD and menu layouts (often under
     * perspective cameras too) keep their thin strokes crisp. */
    if(texture_mips)d->wrap_t|=1u<<13;
    d->layer=layer_active||tint_active?(u32)&texture_layer:0;
    d->overlay=material_overlay;d->light=material_light;
    d->points=points;d->point_size=point_size;d->point_offset=tex_offsets[active_coord&7][1]?point_offset:0;
    /* GX face culling applies to polygon primitives only. CPU-expanded
     * lines and geometry-shader points have no original front/back face. */
    if(points||batch_lines)d->cull=GX_CULL_NONE;
    d->blend=draw.blend|(pixel_format==GX_PF_RGBA6_Z24?MP_DRAW_RGBA6_Z24:0)|(left_capture?MP_DRAW_LEFT_CAPTURE:0)|ghost;
}
static void submit_state(const RenderVertex*v,unsigned count,const DrawState*d){
    if(profile_submit_sequence++%PROFILE_PERIOD)mp_platform_submit(v,count,d);
    else{u32 start=mp_platform_ticks();mp_platform_submit(v,count,d);profile_submit+=(mp_platform_ticks()-start)*PROFILE_PERIOD;}
}
unsigned mp_gx_textured_draws,mp_gx_mipmapped_draws,mp_gx_mipmapped_levels;
volatile unsigned mp_gx_trace_draws; /* Development: report the next N draws' state. */
static void submit_geometry(const RenderVertex*v,unsigned count,const u16*indices,unsigned n,unsigned id,unsigned points){
    DrawState d;resolve_draw(&d,points);d.indices=(u32)indices;d.index_count=n;d.geometry_id=id;
    if(__builtin_expect(mp_gx_trace_draws,0)){--mp_gx_trace_draws;const u32*t0=tev_configuration[0];
        OSReport("Trace draw image=%x fmt=%u %ux%u palfmt=%u rgb=%u alpha=%u blend=%x src=%u dst=%u alphacmp=%x stages=%u tev0 c=%u,%u,%u,%u a=%u,%u,%u,%u gpu=%u flat=%u ch=%u layer=%u verts=%u\n",
            d.image,d.format,d.width,d.height,d.palette_format,d.texture_rgb,d.texture_alpha,d.blend,d.src,d.dst,d.alpha_ref,num_stages,t0[3],t0[4],t0[5],t0[6],t0[7],t0[8],t0[9],t0[10],gpu_shading,flat_shading,raster_channels,d.layer!=0,count);}
    if(d.image){GXTexObj*t=&textures[active_texture&7];++mp_gx_textured_draws;
        if(t->dummy[3]&255){float hi;memcpy(&hi,&t->dummy[7],4);if(hi>=1){++mp_gx_mipmapped_draws;mp_gx_mipmapped_levels+=(unsigned)hi;}}}
    submit_state(v,count,&d);
}
/* Immediate-mode primitives (particles, sprites, HUD quads) arrive one
 * GXBegin at a time, typically 4-6 vertices each, with only TEV colors or
 * matrices changing between them. Each would cost a full native draw. Their
 * vertices are resolved on the CPU (position, color, texture coordinate), so
 * consecutive primitives whose remaining draw state is identical share one
 * batch. The pending batch owns a snapshot of that state; later GX state
 * changes cannot alter it, and every flush submits it first. */
#define MERGE_VERTICES 64
volatile unsigned mp_gx_merge_disable;
unsigned mp_gx_merged_primitives,mp_gx_merge_batches;
static int pending_open;static DrawState pending_draw;static unsigned list_depth;
static void submit_batch(int keep){
    if(batch_index_count){
        if(pending_open){pending_draw.indices=(u32)batch_indices;pending_draw.index_count=batch_index_count;pending_draw.geometry_id=0;
            submit_state(batch,batch_count,&pending_draw);++mp_gx_merge_batches;
            /* A split batch goes on: leave the state comparable again. */
            pending_draw.indices=pending_draw.index_count=0;}
        else{geometry_capture(batch,batch_count,batch_indices,batch_index_count);submit_geometry(batch,batch_count,batch_indices,batch_index_count,0,batch_points);}
    }
    batch_count=0;batch_index_count=0;if(!keep)pending_open=0;
}
static void flush(void){submit_batch(0);}
void mp_gx_display_width(unsigned width){flush();draw.screen_width=width;}
void mp_gx_camera_convergence(float convergence){flush();draw.convergence=convergence;}
/* cost: what was prepared since the last call, as estimated. Its time and that
 * cost add up here (on the thread that runs GX) for port/3ds/pause_pace.h. */
volatile unsigned mp_gx_prepare_ticks,mp_gx_prepare_cost;
/* Lists left out of CHECK draws because decoding took too
 * long: much was evicted. Some lists are decoded in every frame (their texture
 * coordinates follow the camera), so a list that is not cached means nothing. */
volatile unsigned mp_gx_checks_missed[16]; /* by slot */
volatile unsigned mp_gx_check_ticks; /* apart from the others: what is cached says nothing about a cost */
#define CHECK_TICKS (8*40500u) /* for all checks of a frame */
static unsigned prepare_start;
/* Since it began, without taking the model down for its record: that is not
 * a matter of what is cached. */
static unsigned check_ticks(void){extern unsigned mp_platform_still_ticks(void);return mp_platform_ticks()-prepare_start-mp_platform_still_ticks();}
void mp_gx_ghost(unsigned mode,unsigned cost){
    flush();
    if(GHOST_CHECKS(ghost)){
        extern void mp_platform_check_done(void);unsigned ticks=check_ticks();
        check_spent+=ticks;mp_gx_check_ticks+=ticks;mp_platform_check_done();
    }else if((ghost&MP_DRAW_GHOST)==MP_DRAW_GHOST_PREPARE){mp_gx_prepare_ticks+=mp_platform_ticks()-prepare_start;mp_gx_prepare_cost+=cost;}
    ghost=mode;
    if((mode&MP_DRAW_GHOST)==MP_DRAW_GHOST_PREPARE){extern unsigned mp_platform_still_ticks(void);
        prepare_start=mp_platform_ticks()-(GHOST_CHECKS(mode)?mp_platform_still_ticks():0);}
}
/* A model that stands still: recorded while it is drawn, then drawn from that
 * record (port/3ds/still_draw.h, which has the operations). view: the matrix
 * that takes the model from the world to the camera. */
static unsigned still_recording;
static void projection_rows(float(*u)[4]);
void mp_gx_still(unsigned op,unsigned slot,unsigned serial,const float*view){
    extern void mp_platform_still(const void*request);
    static struct{unsigned op,slot,serial;float view[12],projection[4][4];DrawState draw;}r;
    flush();still_recording=op==MP_STILL_RECORD;
    r.op=op;r.slot=slot;r.serial=serial;memcpy(r.view,view,sizeof(r.view));
    projection_rows(r.projection);resolve_draw(&r.draw,0);mp_platform_still(&r);
}
/* Draw this frame, but leave the one before it on the display. */
void mp_gx_hold_frame(void){extern void mp_platform_hold_frame(void);flush();mp_platform_hold_frame();}
void mp_gx_texture_mips(unsigned enable){flush();texture_mips=enable;}
unsigned mp_gx_left_capture(unsigned enabled){flush();unsigned old=left_capture;left_capture=!!enabled;return old;}
static float konst(unsigned sel,unsigned component){if(sel<8)return(8-sel)/8.f;if(sel>=12&&sel<16)return((u8*)&konst_color[sel-12])[component]/255.f;if(sel>=16&&sel<32)return((u8*)&konst_color[sel&3])[(sel-16)/4]/255.f;return 0;}
static void raster_color(float*,GXColor,const float*,const float*,unsigned);
/* The primary colour is the ordinary raster colour, unlit or lit. */
static void prepare_raster_primary(void){
    if(flat_shading){float zero[3]={0};raster_color(flat_color,material[0],zero,zero,0);}
    else {memset(&shade_plan,0,sizeof(shade_plan));shade_plan.valid=1;
        for(unsigned j=0;j<4;++j){shade_plan.out[j].valid=1;if(j==3)shade_plan.out[j].a=1;else shade_plan.out[j].x=1;}}
}
static void prepare_layered_material(void){
    u32*s=tev_configuration[2];GXTexObj*t=&textures[s[1]];GXTlutObj*p=&palettes[t->dummy[4]&31];
    texture_layer=(MPTextureLayer){t->dummy[0],t->dummy[1]>>16,t->dummy[1]&65535,t->dummy[2],
        p->dummy[0],p->dummy[1],p->dummy[2],t->dummy[3]>>16,(t->dummy[3]>>8)&255,(u32)batch_layer_uv,0,0,tev_color[1].a};
    if(texture_layer.format<GX_TF_C4||texture_layer.format>GX_TF_C14X2)texture_layer.palette=texture_layer.palette_format=texture_layer.palette_count=0;
    for(unsigned j=0;j<3;++j)texture_layer.tint|=(u32)(konst(tev_configuration[0][23],j)*255.f+.5f)<<(8*j);
    texture_layer.blend=(u32)(konst(tev_configuration[1][23],0)*255.f+.5f);
    /* Preserve the ordinary lit raster color; textures and clamps are now
     * evaluated in the fragment combiner with their independent coordinates. */
    prepare_raster_primary();
}
static void prepare_shield_material(unsigned mode){
    memset(&texture_layer,0,sizeof(texture_layer));
    active_texture=tev_configuration[1][1];active_coord=tev_configuration[1][0];
    if(mode==MP_FRAGMENT_SHIELD_START){
        GXTexObj*t=&textures[active_texture];GXTlutObj*p=&palettes[t->dummy[4]&31];
        texture_layer=(MPTextureLayer){t->dummy[0],t->dummy[1]>>16,t->dummy[1]&65535,t->dummy[2],
            p->dummy[0],p->dummy[1],p->dummy[2],t->dummy[3]>>16,(t->dummy[3]>>8)&255,(u32)batch_layer_uv};
        if(texture_layer.format<GX_TF_C4||texture_layer.format>GX_TF_C14X2)texture_layer.palette=texture_layer.palette_format=texture_layer.palette_count=0;
        layer_coord=active_coord;active_texture=tev_configuration[2][1];active_coord=tev_configuration[2][0];
    }
    float tint[4],highlight[4],base[4];
    for(unsigned j=0;j<4;++j){tint[j]=konst(tev_configuration[0][23],j);highlight[j]=konst(tev_configuration[1][23],j);base[j]=konst(tev_configuration[2][23],j);}
    base[3]=tev_color[1].a/255.f;
    /* No raster or lighting inputs occur in this matched program. Keeping
     * the low endpoint in the ordinary primary-color shader retains cached
     * geometry for held shields and adds no per-vertex texture work. */
    flat_shading=1;
    mp_shield_parameters(mode,tint,highlight,base,konst(tev_configuration[3][23],0),konst(tev_configuration[1][24],3),flat_color,&texture_layer);
}
/* The base texture is stage 0's; the second texture rides the layer with its
 * own coordinate. Stage 0's constant is the only colour input: no raster or
 * lighting, so the primary colour is flat and carries the same constant. */
static void prepare_cursor_material(void){
    u32*s=tev_configuration[1];GXTexObj*t=&textures[s[1]];GXTlutObj*p=&palettes[t->dummy[4]&31];
    texture_layer=(MPTextureLayer){t->dummy[0],t->dummy[1]>>16,t->dummy[1]&65535,t->dummy[2],
        p->dummy[0],p->dummy[1],p->dummy[2],t->dummy[3]>>16,(t->dummy[3]>>8)&255,(u32)batch_layer_uv};
    if(texture_layer.format<GX_TF_C4||texture_layer.format>GX_TF_C14X2)texture_layer.palette=texture_layer.palette_format=texture_layer.palette_count=0;
    texture_layer.mode=MP_FRAGMENT_DECAL;
    texture_layer.tint=mp_cursor_constant(tev_configuration,(const unsigned char(*)[4])tev_color,(const unsigned char(*)[4])konst_color);
    active_texture=tev_configuration[0][1];active_coord=tev_configuration[0][0];layer_coord=s[0];
    flat_shading=1;for(unsigned j=0;j<4;++j)flat_color[j]=((texture_layer.tint>>(8*j))&255)/255.f;
}
/* As the cursor's, with the raster colour in place of its constant. */
static void prepare_decal_material(void){
    u32*s=tev_configuration[1];GXTexObj*t=&textures[s[1]];GXTlutObj*p=&palettes[t->dummy[4]&31];
    texture_layer=(MPTextureLayer){t->dummy[0],t->dummy[1]>>16,t->dummy[1]&65535,t->dummy[2],
        p->dummy[0],p->dummy[1],p->dummy[2],t->dummy[3]>>16,(t->dummy[3]>>8)&255,(u32)batch_layer_uv};
    if(texture_layer.format<GX_TF_C4||texture_layer.format>GX_TF_C14X2)texture_layer.palette=texture_layer.palette_format=texture_layer.palette_count=0;
    texture_layer.mode=MP_FRAGMENT_RASTER_DECAL;
    active_texture=tev_configuration[0][1];active_coord=tev_configuration[0][0];layer_coord=s[0];
    prepare_raster_primary();
}
/* One texture and one coordinate, like the held shield: constants only, so
 * the primary colour is flat and cached geometry still applies. */
static void prepare_mask_material(void){
    memset(&texture_layer,0,sizeof(texture_layer));
    active_texture=tev_configuration[0][1];active_coord=tev_configuration[0][0];
    flat_shading=1;
    mp_mask_parameters(tev_configuration,(const unsigned char(*)[4])tev_color,(const unsigned char(*)[4])konst_color,flat_color,&texture_layer);
}
static float color_arg(unsigned a,unsigned k,float reg[4][4],const float*ras,unsigned sel){if(a<8)return reg[a/2][(a&1)?3:k];if(a==8||a==9)return 1;if(a==10)return ras[k];if(a==11)return ras[3];if(a==12)return 1;if(a==13)return .5f;if(a==14)return konst(sel,k);return 0;}
static float alpha_arg(unsigned a,float reg[4][4],const float*ras,unsigned sel){if(a<4)return reg[a][3];if(a==4)return 1;if(a==5)return ras[3];if(a==6)return konst(sel,3);return 0;}
static float tev_op(float a,float b,float c,float d,unsigned op,unsigned bias,unsigned scale,unsigned clamp){float value;if(op>=8)value=d+(((op&1)?a==b:a>b)?c:0);else value=d+(op==1?-1:1)*(a*(1-c)+b*c)+(bias==1?.5f:bias==2?-.5f:0);static const float scales[]={1,2,4,.5f};value*=scales[scale&3];if(clamp){if(value<0)value=0;if(value>1)value=1;}return value;}
static void shade(float*out,const float raster[2][4]){if(!num_stages){memcpy(out,raster[0],16);return;}float reg[4][4];for(unsigned i=0;i<4;++i)for(unsigned k=0;k<4;++k)reg[i][k]=((u8*)&tev_color[i])[k]/255.f;for(unsigned i=0;i<num_stages&&i<16;++i){u32*s=tev_configuration[i];float value[4],ras[4];mp_raster_select(ras,raster,s[2]);for(unsigned k=0;k<3;++k)value[k]=tev_op(color_arg(s[3],k,reg,ras,s[23]),color_arg(s[4],k,reg,ras,s[23]),color_arg(s[5],k,reg,ras,s[23]),color_arg(s[6],k,reg,ras,s[23]),s[11],s[12],s[13],s[14]);value[3]=tev_op(alpha_arg(s[7],reg,ras,s[24]),alpha_arg(s[8],reg,ras,s[24]),alpha_arg(s[9],reg,ras,s[24]),alpha_arg(s[10],reg,ras,s[24]),s[16],s[17],s[18],s[19]);for(unsigned k=0;k<3;++k)reg[s[15]&3][k]=value[k];reg[s[20]&3][3]=value[3];}memcpy(out,reg[0],16);}
static void triangle(unsigned a,unsigned b,unsigned c){batch_indices[batch_index_count++]=a;batch_indices[batch_index_count++]=b;batch_indices[batch_index_count++]=c;}
static unsigned shade_stages(void){return (num_stages<16?num_stages:16)-overlay_stages;}
/* Make the last stage pass the previous colour through while only its alpha is
 * wanted. Swapping twice restores it; nothing is recorded as a state change. */
static void overlay_swap(u32 color[5]){
    if(!overlay_alpha)return;
    u32*s=tev_configuration[num_stages-1];
    for(unsigned i=0;i<4;++i){u32 value=s[3+i];s[3+i]=color[i];color[i]=value;}
    u32 clamp=s[14];s[14]=color[4];color[4]=clamp;
}
#define OVERLAY_PASS {GX_CC_ZERO,GX_CC_ZERO,GX_CC_ZERO,GX_CC_CPREV,GX_TRUE}
/* shade() without the colours the combiner applies. */
static void shade_material(float*out,const float raster[2][4]){
    u32 color[5]=OVERLAY_PASS;overlay_swap(color);
    unsigned stages=num_stages;num_stages=shade_stages();shade(out,raster);num_stages=stages;
    overlay_swap(color);
}
static float dot3(const float*a,const float*b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
static void raster_color(float*out,GXColor vertex_color,const float*eye,const float*normal,unsigned channel){
    const u8*vc=(const u8*)&vertex_color;
    for(unsigned part=0;part<2;++part){
        u32*config=channel_configuration[(part?GX_ALPHA0:GX_COLOR0)+channel];
        const u8*mat=config[2]==GX_SRC_VTX?vc:(const u8*)&material[channel];
        const u8*amb=config[1]==GX_SRC_VTX?vc:(const u8*)&ambient[channel];
        float illumination[4];for(unsigned k=0;k<4;++k)illumination[k]=config[0]?amb[k]/255.f:1;
        if(config[0])for(unsigned i=0;i<8;++i)if(config[3]&(1u<<i)){
            const GXLightObj*l=&lights[i];const float*lp=(const float*)&l->dummy[10],*dir=(const float*)&l->dummy[13];
            float delta[3]={lp[0]-eye[0],lp[1]-eye[1],lp[2]-eye[2]},distance=sqrtf(dot3(delta,delta));
            if(distance>0)for(int j=0;j<3;++j)delta[j]/=distance;else memcpy(delta,normal,12);
            float diffuse=config[4]==GX_DF_NONE?1:dot3(normal,delta);if(config[4]==GX_DF_CLAMP&&diffuse<0)diffuse=0;
            float attenuation=1;
            if(config[5]==GX_AF_SPOT){
                const float*a=(const float*)&l->dummy[4],*k=(const float*)&l->dummy[7];float cosine=dot3(delta,dir);if(cosine<0)cosine=0;
                float num=a[0]+a[1]*cosine+a[2]*cosine*cosine,den=k[0]+k[1]*distance+k[2]*distance*distance;
                attenuation=den>0&&num>0?num/den:0;
            }else if(config[5]==GX_AF_SPEC){
                const float*a=(const float*)&l->dummy[4],*k=(const float*)&l->dummy[7];float cosine=dot3(normal,dir);if(cosine<0||dot3(normal,delta)<0)cosine=0;
                float num=a[0]+a[1]*cosine+a[2]*cosine*cosine,den=k[0]+k[1]*cosine+k[2]*cosine*cosine;
                attenuation=den>0&&num>0?num/den:0;
            }
            const u8*color=(const u8*)&l->dummy[3];for(unsigned k=0;k<4;++k)illumination[k]+=diffuse*attenuation*color[k]/255.f;
        }
        for(unsigned k=part?3:0;k<(part?4:3);++k){float light=illumination[k];if(light<0)light=0;if(light>1)light=1;out[k]=mat[k]/255.f*light;}
    }
}
#if defined(MP_CLAMPED_SHADE_TEST) || defined(MP_CLAMPED_SHADE)
/* Keep only constants that the color evaluator can read before overwrite.
 * This is conservative: even dead stage results retain their input keys.
 * RGB/alpha outputs are committed together after both sets of inputs read. */
static void shade_constant_mask(const u32 config[16][30],unsigned stages,u32*colors,u32*konst){
    u32 written=0,read=0,kread=0;
    for(unsigned i=0;i<stages&&i<16;++i){const u32*s=config[i];
        for(unsigned j=3;j<11;++j){unsigned arg=s[j],mask=0,sel=0,kmask=j<7?7:8;
            if(j<7){if(arg<8)mask=((arg&1)?8:7)<<((arg/2)*4);else if(arg==14)sel=s[23];}
            else {if(arg<4)mask=8<<(arg*4);else if(arg==6)sel=s[24];}
            read|=mask&~written;
            if(sel>=12&&sel<16)kread|=kmask<<((sel-12)*4);
            else if(sel>=16&&sel<32)kread|=1u<<((sel&3)*4+(sel-16)/4);
        }
        written|=(7u<<((s[15]&3)*4))|(8u<<((s[20]&3)*4));
    }
    if(stages)read|=15&~written; /* Final PREV may retain an initial component. */
    *colors=read;*konst=kread;
}
static void canonical_shade_key(ShadeKey*key){
    u32 colors,konst;shade_constant_mask(tev_configuration,key->stages,&colors,&konst);
    for(unsigned i=0;i<16;++i){if(!(colors&(1u<<i)))((u8*)key->colors)[i]=0;if(!(konst&(1u<<i)))((u8*)key->konst)[i]=0;}
    /* Non-flat compilation only consumes raster alpha from key.alpha; the
     * material RGB stays in the live lighting/uniform state, outside this key. */
    if(!flat_shading)memset(key->material,0,sizeof(key->material));
}
#endif
/* The compact cache shares one structural program across animated bindings.
 * Keep the legacy cache independently selectable in the development build. */
#ifdef MP_MATERIAL_PROGRAM_TEST
static void prepare_material_program(void){
    clamped_plan.valid=0;
    ShadeBindingKey binding={0};ShadeKey*key=&binding.key;
    key->stages=num_stages<16?num_stages:16;
    key->flat=flat_shading|(shade_legacy_clamp<<1)|((!shade_clamped_disable)<<2);
    memcpy(key->material,material,sizeof(material));memcpy(key->colors,tev_color,sizeof(tev_color));memcpy(key->konst,konst_color,sizeof(konst_color));
    float raw_alpha[2];
    for(unsigned ch=0;ch<2;++ch){u32*a=channel_configuration[GX_ALPHA0+ch];
        raw_alpha[ch]=key->alpha[ch]=!a[0]&&(a[2]==GX_SRC_REG||!descriptors[GX_VA_CLR0+ch])?material[ch].a/255.f:-1;}
    const MPMaterialProgram*p=mp_material_program_get(&material_programs,tev_configuration,key->stages);
    shade_program_hits=material_programs.hits;shade_program_misses=material_programs.misses;
    if(material_bindings_reset!=material_programs.resets){memset(material_bindings,0,sizeof(material_bindings));material_bindings_reset=material_programs.resets;}
    binding.program=p->serial;
    mp_material_bind_constants(p,flat_shading,(u8*)key->material,(u8*)key->colors,(u8*)key->konst,key->alpha);
    unsigned hash=2166136261u;
    for(unsigned i=0;i<sizeof(binding)/4;++i)hash=(hash^((u32*)&binding)[i])*16777619u;
    ShadeBinding*set=material_bindings+(hash&255)*4,*slot=set,*hit=NULL;
    for(unsigned i=0;i<4;++i){ShadeBinding*e=set+i;
        if(e->stamp&&e->hash==hash&&!geometry_table_compare(&binding,&e->key,sizeof(binding))){hit=e;break;}
        if(e->stamp<slot->stamp)slot=e;
    }
    if(hit){++shade_hits;++shade_binding_hits;hit->stamp=material_programs.clock;
        if(!shade_validate){if(flat_shading)memcpy(flat_color,hit->flat_color,16);else shade_plan=hit->plan;
            if(hit->clamped.valid){clamped_plan=hit->clamped;++shade_clamped_hits;}
            return;
        }
    }else{++shade_misses;++shade_binding_misses;}
    /* Compile with the ORIGINAL values, not masked cache-key constants.
     * Validation therefore detects an incorrectly declared dependency. */
    if(flat_shading){float zero[3]={0},ras[2][4]={{0}};raster_color(ras[0],material[0],zero,zero,0);
        if(raster_channels&2)raster_color(ras[1],material[1],zero,zero,1);shade(flat_color,ras);}
    else{float colors[4][4],konst[4][4];
        for(unsigned i=0;i<4;++i)for(unsigned j=0;j<4;++j){colors[i][j]=((u8*)&tev_color[i])[j]/255.f;konst[i][j]=((u8*)&konst_color[i])[j]/255.f;}
        mp_shade_compile_channels(&shade_plan,tev_configuration,num_stages,colors,konst,raw_alpha);
        if(!shade_plan.valid&&!shade_clamped_disable){mp_clamped_compile(&clamped_plan,tev_configuration,num_stages,colors,konst,raw_alpha);shade_clamped_hits+=clamped_plan.valid;}
    }
    if(hit){
        if(flat_shading?memcmp(flat_color,hit->flat_color,16):memcmp(&shade_plan,&hit->plan,sizeof(shade_plan)))
            HSD_Panic(__FILE__,__LINE__,"Shared material program differs from original TEV evaluation");
        if(clamped_plan.valid!=hit->clamped.valid||(clamped_plan.valid&&memcmp(&clamped_plan,&hit->clamped,sizeof(clamped_plan))))
            HSD_Panic(__FILE__,__LINE__,"Shared clamped material differs from original compilation");
        ++shade_checks;++shade_program_checks;return;
    }
    slot->stamp=material_programs.clock;slot->hash=hash;slot->key=binding;
    if(flat_shading)memcpy(slot->flat_color,flat_color,16);else slot->plan=shade_plan;
    slot->clamped.valid=clamped_plan.valid;if(clamped_plan.valid)slot->clamped=clamped_plan;
}
#endif
/* The raster alphas when constant, otherwise -1. */
static void raster_alphas(float alpha[2]){
    for(unsigned ch=0;ch<2;++ch){u32*a=channel_configuration[GX_ALPHA0+ch];
        alpha[ch]=!a[0]&&(a[2]==GX_SRC_REG||!descriptors[GX_VA_CLR0+ch])?material[ch].a/255.f:-1;}
}
/* The added light needs the raster alpha of its stage in the primary colour:
 * the alpha the first n stages compute must be exactly that. */
static int overlay_light_alpha(unsigned n){
    if(flat_shading)return 0;
    float alpha[2],colors[4][4],konst[4][4];raster_alphas(alpha);
    for(unsigned i=0;i<4;++i)for(unsigned j=0;j<4;++j){colors[i][j]=((u8*)&tev_color[i])[j]/255.f;konst[i][j]=((u8*)&konst_color[i])[j]/255.f;}
    MPShadePlan plan;mp_shade_compile_channels(&plan,tev_configuration,n,colors,konst,alpha);
    MPShadeValue a=plan.out[3],r=mp_shade_raster(tev_configuration[n][2],3,alpha);
    return a.valid&&!a.clamped&&a.c==r.c&&a.x==r.x&&a.a==r.a&&a.y==r.y&&a.b==r.b;
}
static void overlay_reset(void){material_overlay=material_light=0;overlay_stages=overlay_alpha=0;}
static void overlay_select(void){
    overlay_reset();if(mp_gx_overlay_disable)return;
    const unsigned char(*colors)[4]=(const unsigned char(*)[4])tev_color,(*konst)[4]=(const unsigned char(*)[4])konst_color;
    unsigned kind=mp_overlay_material(tev_configuration,num_stages,colors,konst,&material_overlay);
    if(kind==MP_OVERLAY_COLOR){overlay_alpha=1;return;}
    overlay_stages=kind==MP_OVERLAY_STAGE;
    unsigned n=num_stages-overlay_stages;uint32_t light;
    if(mp_overlay_light(tev_configuration,n,colors,konst,&light)&&overlay_light_alpha(n-1)){material_light=light;++overlay_stages;}
}
static void prepare_material_stages(void);
static void prepare_material(void)
{
#ifdef MP_MATERIAL_PROGRAM_TEST
    if(!shade_program_disable){overlay_reset();prepare_material_program();return;}
#endif
    overlay_select();
    u32 color[5]=OVERLAY_PASS;overlay_swap(color);prepare_material_stages();overlay_swap(color);
}
static void prepare_material_stages(void)
{
    ShadeKey key;key.stages=shade_stages();key.flat=flat_shading|(shade_legacy_clamp<<1);
#if defined(MP_CLAMPED_SHADE_TEST) || defined(MP_CLAMPED_SHADE)
    clamped_plan.valid=0;key.flat|=(!shade_clamped_disable)<<2;
#endif
    memcpy(key.material,material,sizeof(material));memcpy(key.colors,tev_color,sizeof(tev_color));memcpy(key.konst,konst_color,sizeof(konst_color));
    raster_alphas(key.alpha);
#if defined(MP_CLAMPED_SHADE_TEST) || defined(MP_CLAMPED_SHADE)
    if(!shade_clamped_disable)canonical_shade_key(&key);
#endif
    unsigned bytes=key.stages*sizeof(tev_configuration[0]),hash=2166136261u;
    for(unsigned i=0;i<sizeof(key)/4;++i)hash=(hash^((u32*)&key)[i])*16777619u;
    for(unsigned i=0;i<bytes/4;++i)hash=(hash^((u32*)tev_configuration)[i])*16777619u;
    ShadeCache*set=shade_cache+(hash&63)*4,*slot=set,*hit=NULL;++shade_clock;
    for(unsigned i=0;i<4;++i){ShadeCache*e=set+i;
        if(e->stamp&&e->hash==hash&&!geometry_table_compare(&key,&e->key,sizeof(key))&&!geometry_table_compare(tev_configuration,e->config,bytes)){hit=e;break;}
        if(e->stamp<slot->stamp)slot=e;
    }
    if(hit){++shade_hits;hit->stamp=shade_clock;
        if(!shade_validate){if(flat_shading)memcpy(flat_color,hit->flat_color,16);else shade_plan=hit->plan;
#if defined(MP_CLAMPED_SHADE_TEST) || defined(MP_CLAMPED_SHADE)
            if(hit->clamped.valid){clamped_plan=hit->clamped;++shade_clamped_hits;}
#endif
            return;}
    }else ++shade_misses;
    if(flat_shading){float zero[3]={0},ras[2][4]={{0}};raster_color(ras[0],material[0],zero,zero,0);
        if(raster_channels&2)raster_color(ras[1],material[1],zero,zero,1);shade_material(flat_color,ras);}
    else {float colors[4][4],konst[4][4];for(unsigned i=0;i<4;++i)for(unsigned j=0;j<4;++j){colors[i][j]=((u8*)&tev_color[i])[j]/255.f;konst[i][j]=((u8*)&konst_color[i])[j]/255.f;}
        mp_shade_compile_channels(&shade_plan,tev_configuration,key.stages,colors,konst,key.alpha);
#if defined(MP_CLAMPED_SHADE_TEST) || defined(MP_CLAMPED_SHADE)
        if(!shade_plan.valid&&!shade_clamped_disable){
            mp_clamped_compile(&clamped_plan,tev_configuration,key.stages,colors,konst,key.alpha);
            shade_clamped_hits+=clamped_plan.valid;
        }
#endif
    }
    if(hit){
        if(flat_shading?memcmp(flat_color,hit->flat_color,16):memcmp(&shade_plan,&hit->plan,sizeof(shade_plan)))
            HSD_Panic(__FILE__,__LINE__,"Cached material differs from fresh TEV evaluation");
#if defined(MP_CLAMPED_SHADE_TEST) || defined(MP_CLAMPED_SHADE)
        if(clamped_plan.valid!=hit->clamped.valid||(clamped_plan.valid&&memcmp(&clamped_plan,&hit->clamped,sizeof(clamped_plan))))
            HSD_Panic(__FILE__,__LINE__,"Cached clamped material differs from fresh compilation");
#endif
        ++shade_checks;return;
    }
    slot->stamp=shade_clock;slot->hash=hash;slot->key=key;memcpy(slot->config,tev_configuration,bytes);
    if(flat_shading)memcpy(slot->flat_color,flat_color,16);else slot->plan=shade_plan;
#if defined(MP_CLAMPED_SHADE_TEST) || defined(MP_CLAMPED_SHADE)
    slot->clamped.valid=clamped_plan.valid;if(clamped_plan.valid)slot->clamped=clamped_plan;
#endif
}
#ifdef MP_RENDER_REWORK_TEST
volatile unsigned gpu_clamped_disable;
#else
#define gpu_clamped_disable 0
#endif
unsigned gpu_clamped_draws,gpu_clamped_vertices;
/* A light's contribution at an eye-space point, before the normal term. */
static float light_weight(unsigned i,unsigned mode,const float*point){
    const GXLightObj*l=&lights[i];const u8*c=(const u8*)&l->dummy[3];
    float weight=(c[0]*.299f+c[1]*.587f+c[2]*.114f)/255.f;
    if(mode!=GX_AF_SPOT)return weight;
    const float*lp=(const float*)&l->dummy[10],*dir=(const float*)&l->dummy[13],*a=(const float*)&l->dummy[4],*k=(const float*)&l->dummy[7];
    float delta[3]={lp[0]-point[0],lp[1]-point[1],lp[2]-point[2]},distance=sqrtf(dot3(delta,delta));
    float cosine=distance>0?dot3(delta,dir)/distance:1;if(cosine<0)cosine=0;
    float num=a[0]+a[1]*cosine+a[2]*cosine*cosine,den=k[0]+k[1]*distance+k[2]*distance*distance;
    return den>0&&num>0?weight*num/den:0;
}
/* Camera to screen, as the shaders use it. */
static void projection_rows(float(*u)[4]){
    float sx=1,sy=1,ox=0,oy=0,sz=1,oz=0;
    if(viewport[2]>0&&viewport[3]>0){sx=viewport[2]/640.f;sy=viewport[3]/480.f;
        ox=(2*viewport[0]+viewport[2]-640.f)/640.f;oy=(480.f-2*viewport[1]-viewport[3])/480.f;
        sz=viewport[5]-viewport[4];oz=viewport[5]-1.f;}
    for(int j=0;j<4;++j){
        u[0][j]=projection[1][j]*sy+projection[3][j]*oy;
        u[1][j]=-projection[0][j]*sx-projection[3][j]*ox;
        u[2][j]=(ztexture[0]==GX_ZT_REPLACE&&ztexture[1]==GX_TF_Z8?0:projection[2][j]*sz)+projection[3][j]*oz;
        u[3][j]=projection[3][j];
    }
}
static int prepare_gpu_shading(void)
{
    gpu_reject_reason=1;
    if(gpu_disable)return 0;
    gpu_reject_reason=2;
    unsigned post=0,second=shade_plan.second;
#if defined(MP_CLAMPED_SHADE_TEST) || defined(MP_CLAMPED_SHADE)
    post=!gpu_clamped_disable&&!shade_clamped_disable&&!flat_shading&&!shade_plan.valid&&clamped_plan.valid;
    if(post)second=clamped_plan.second;
#endif
    if(!flat_shading&&!shade_plan.valid&&!post)return 0;
    gpu_uniforms.post_transform=post;
    gpu_reject_reason=3;
    float(*u)[4]=gpu_uniforms.value;
    memset(u+MP_GPU_LIGHT_COLOR,0,4*16);unsigned slot=0;
    /* PICA has four light slots. Past four contributing lights (Hyrule
     * maze: two point lights and three spots), keep the four contributing
     * most at the object's origin: the CPU path's attenuation there, scaled
     * by colour luminance. That is exact when the others' cones or falloff
     * miss the object, and closest otherwise; the CPU path it replaces cost
     * about 12x the display-list time. */
    unsigned keep[2]={0xFF,0xFF};
    {
        struct{float weight;unsigned ch,light;}candidate[16];unsigned count=0;
        const float(*m)[4]=position_mtx[(current_mtx/3)&63];const float center[3]={m[0][3],m[1][3],m[2][3]};
        for(unsigned ch=0;ch<2;++ch){u32*rgb=channel_configuration[GX_COLOR0+ch];
            if(flat_shading||(ch&&!second)||!rgb[0])continue;
            for(unsigned i=0;i<8;++i)if(rgb[3]&(1u<<i)){const u8*c=(const u8*)&lights[i].dummy[3];
                if(c[0]||c[1]||c[2]){candidate[count].weight=light_weight(i,rgb[5],center);candidate[count].ch=ch;candidate[count++].light=i;}}
        }
        if(count>4){
            keep[0]=keep[1]=0;
            for(unsigned pick=0;pick<4;++pick){unsigned best=count;
                for(unsigned k=0;k<count;++k)if(candidate[k].light<8&&(best==count||candidate[k].weight>candidate[best].weight))best=k;
                keep[candidate[best].ch]|=1u<<candidate[best].light;candidate[best].light=8;}
            ++gpu_light_selections;
        }
    }
    for(unsigned ch=0;ch<2;++ch){u32*rgb=channel_configuration[GX_COLOR0+ch];
        int needed=!flat_shading&&(!ch||second);
        if(needed){
            gpu_reject_reason=3;if(channel_configuration[GX_ALPHA0+ch][0])return 0;
            gpu_reject_reason=4;if(rgb[0]&&rgb[1]==GX_SRC_VTX)return 0;
            gpu_reject_reason=5;if(ch&&descriptors[GX_VA_CLR1]&&(rgb[2]==GX_SRC_VTX||channel_configuration[GX_ALPHA1][2]==GX_SRC_VTX))return 0;
        }
        u[MP_GPU_CONFIG+ch][0]=needed&&rgb[0];u[MP_GPU_CONFIG+ch][1]=rgb[4]==GX_DF_NONE;
        u[MP_GPU_CONFIG+ch][2]=rgb[4]==GX_DF_CLAMP;u[MP_GPU_CONFIG+ch][3]=rgb[5];
        for(int j=0;j<4;++j)u[MP_GPU_AMBIENT+ch][j]=((u8*)&ambient[ch])[j]/255.f;
        if(needed&&rgb[0])for(unsigned i=0;i<8;++i)if(rgb[3]&(1u<<i)){
            /* A black light adds nothing to this colour channel (every GX
             * attenuation mode scales the light colour); it needs no slot. */
            {const u8*c=(const u8*)&lights[i].dummy[3];if(!c[0]&&!c[1]&&!c[2]){++gpu_black_lights;continue;}}
            if(!(keep[ch]&(1u<<i)))continue;
            gpu_reject_reason=6;if(slot==4)return 0;
            const GXLightObj*l=&lights[i];float*attenuation=u[MP_GPU_ATTENUATION+slot],*cosine=u[MP_GPU_COS_ATTENUATION+slot];
            attenuation[0]=cosine[0]=1;attenuation[1]=attenuation[2]=attenuation[3]=cosine[1]=cosine[2]=cosine[3]=0;
            if(rgb[5]!=GX_AF_NONE){memcpy(attenuation,&l->dummy[7],12);memcpy(cosine,&l->dummy[4],12);}
            float*p=u[MP_GPU_LIGHT_POS+slot];memcpy(p,&l->dummy[10],12);p[3]=1;
            float length=sqrtf(dot3(p,p));
            /* Infinite GX lights exceed the PICA float24 exponent range. */
            gpu_reject_reason=7;if(length>1.e10f){if(rgb[5]==GX_AF_SPOT&&(attenuation[1]!=0||attenuation[2]!=0))return 0;for(int j=0;j<3;++j)p[j]/=length;p[3]=0;}
            memcpy(u[MP_GPU_LIGHT_DIR+slot],&l->dummy[13],12);u[MP_GPU_LIGHT_DIR+slot][3]=0;
            const u8*c=(const u8*)&l->dummy[3];for(int j=0;j<3;++j)u[MP_GPU_LIGHT_COLOR+slot][j]=c[j]/255.f;
            u[MP_GPU_LIGHT_COLOR+slot][3]=ch+1;++slot;
        }
    }
    gpu_uniforms.matrix_rows=descriptors[GX_VA_PNMTXIDX]?30:3;
    gpu_uniforms.constant_color=flat_shading!=0;
    if(descriptors[GX_VA_PNMTXIDX]){
        memcpy(u+MP_GPU_POS,position_mtx,30*16);memcpy(u+MP_GPU_NORMAL,normal_mtx,30*16);
    }else{
        memcpy(u+MP_GPU_POS,position_mtx[(current_mtx/3)&63],3*16);
        memcpy(u+MP_GPU_NORMAL,normal_mtx[(current_mtx/3)&63],3*16);
    }
    projection_rows(u+MP_GPU_PROJECTION);
    for(int j=0;j<4;++j){
        u[MP_GPU_SHADE][j]=flat_shading?flat_color[j]:shade_plan.out[j].c;
        u[MP_GPU_SHADE+1][j]=flat_shading?0:shade_plan.out[j].x;
        u[MP_GPU_SHADE+2][j]=flat_shading?0:shade_plan.out[j].a;
        u[MP_GPU_SHADE+3][j]=flat_shading?0:shade_plan.out[j].y;
        u[MP_GPU_SHADE+4][j]=flat_shading?0:shade_plan.out[j].b;
        u[MP_GPU_MATERIAL1][j]=((u8*)&material[1])[j]/255.f;
        unsigned source=channel_configuration[j==3?GX_ALPHA0:GX_COLOR0][2];
        gpu_uniforms.material0[j]=source==GX_SRC_VTX&&descriptors[GX_VA_CLR0]?-1:((u8*)&material[0])[j]/255.f;
        u[MP_GPU_CLAMP][j]=flat_shading?0:shade_plan.clamp[j];
#if defined(MP_CLAMPED_SHADE_TEST) || defined(MP_CLAMPED_SHADE)
        if(post){
            for(unsigned k=0;k<5;++k)u[MP_GPU_SHADE+k][j]=clamped_plan.coefficients[k][j];
            u[MP_GPU_CLAMP][j]=clamped_plan.clamp[j];
            gpu_uniforms.post_scale[j]=clamped_plan.scale[j];gpu_uniforms.post_bias[j]=clamped_plan.bias[j];
        }
#endif
    }
    gpu_reject_reason=0;gpu_clamped_draws+=post;return 1;
}
static void texture_coord(float out[2],const float uv[2],const float pos[3],const float normal[3],unsigned coord){
    u32*gen=texgen_configuration[coord&7];float tc[3]={uv[0],uv[1],1};
    if(gen[1]==GX_TG_POS)memcpy(tc,pos,12);else if(gen[1]==GX_TG_NRM)memcpy(tc,normal,12);
    if(gen[2]!=GX_IDENTITY&&gen[2]/3<64){MtxPtr t=gen[2]<30?position_mtx[gen[2]/3]:texture_mtx[gen[2]/3];float result[3]={0,0,1};for(int k=0;k<(gen[0]==GX_TG_MTX2x4?2:3);++k)result[k]=t[k][0]*tc[0]+t[k][1]*tc[1]+t[k][2]*tc[2]+t[k][3];memcpy(tc,result,12);}
    if(gen[0]==GX_TG_MTX2x4)tc[2]=1;
    if(gen[3]){float length=sqrtf(tc[0]*tc[0]+tc[1]*tc[1]+tc[2]*tc[2]);if(length>0)for(int k=0;k<3;++k)tc[k]/=length;}
    if(gen[4]!=GX_PTIDENTITY&&gen[4]/3<64){MtxPtr t=texture_mtx[gen[4]/3];float result[3];for(int k=0;k<3;++k)result[k]=t[k][0]*tc[0]+t[k][1]*tc[1]+t[k][2]*tc[2]+t[k][3];memcpy(tc,result,12);}
    if(gen[0]==GX_TG_MTX3x4&&tc[2]!=0){tc[0]/=tc[2];tc[1]/=tc[2];}out[0]=tc[0];out[1]=tc[1];
}
static void vertex(const u8*bytes)
{
    int expanded=primitive==GX_LINES||primitive==GX_LINESTRIP;
    float pos[3]={0},normal[3]={0,0,1},uv[2]={0};GXColor color[2]={material[0],material[1]};unsigned matrix=current_mtx;
    for(unsigned i=0;i<field_count;++i){
        const u8*p=bytes+fields[i].offset,*data=p;unsigned mode=fields[i].mode;
        if(mode!=GX_DIRECT){unsigned offset=(mode==GX_INDEX8?*p:short_be(p))*fields[i].stride;data=fields[i].array+offset;
            if(geometry_record){unsigned a=fields[i].kind;unsigned n=a==GX_VA_CLR0||a==GX_VA_CLR1?direct_size(a,formats[vertex_format][a]):a<GX_VA_POS?1:fields[i].count*component_size(fields[i].type);
                if(offset<geometry_min[i])geometry_min[i]=offset;if(offset+n>geometry_max[i])geometry_max[i]=offset+n;}
        }
        unsigned a=fields[i].kind;
        if(a==GX_VA_PNMTXIDX)matrix=*data;
        else if(a==GX_VA_CLR0||a==GX_VA_CLR1)color[a-GX_VA_CLR0]=rgba(data,fields[i].type);
        else mp_vertex_components(a==GX_VA_POS?pos:a==GX_VA_NRM?normal:uv,data,fields[i].type,fields[i].count,fields[i].scale);
    }
    RenderVertex v;
    if(!expanded&&gpu_shading&&(!descriptors[GX_VA_PNMTXIDX]||matrix<30)){
        ++gpu_vertices;gpu_clamped_vertices+=gpu_uniforms.post_transform;memcpy(v.pos,pos,12);v.pos[3]=1;memcpy(v.normal,normal,12);
        v.normal[3]=descriptors[GX_VA_PNMTXIDX]?(matrix/3)*3:0;
        for(unsigned j=0;j<4;++j)v.color[j]=descriptors[GX_VA_CLR0]?((u8*)&color[0])[j]/255.f:1;
    }else{
    geometry_cancel();
    v.normal[0]=v.normal[1]=v.normal[2]=0;v.normal[3]=-1;
    float eye[4]={0,0,0,1};MtxPtr m=position_mtx[(matrix/3)&63];
    for(int r=0;r<3;++r)eye[r]=m[r][0]*pos[0]+m[r][1]*pos[1]+m[r][2]*pos[2]+m[r][3];
    for(int r=0;r<4;++r)v.pos[r]=projection[r][0]*eye[0]+projection[r][1]*eye[1]+projection[r][2]*eye[2]+projection[r][3];
    if(flat_shading){++flat_vertices;memcpy(v.color,flat_color,sizeof(flat_color));}
    else {
        float eye_normal[3]={0,0,1};
        if(channel_configuration[GX_COLOR0][0]||channel_configuration[GX_ALPHA0][0]||((raster_channels&2)&&(channel_configuration[GX_COLOR1][0]||channel_configuration[GX_ALPHA1][0]))){
            MtxPtr nm=normal_mtx[(matrix/3)&63];
            for(int r=0;r<3;++r)eye_normal[r]=nm[r][0]*normal[0]+nm[r][1]*normal[1]+nm[r][2]*normal[2];
            float length=sqrtf(dot3(eye_normal,eye_normal));if(length>0)for(int r=0;r<3;++r)eye_normal[r]/=length;
        }
        float ras[2][4]={{0}};raster_color(ras[0],color[0],eye,eye_normal,0);
        if(raster_channels&2)raster_color(ras[1],color[1],eye,eye_normal,1);
        if(shade_plan.valid){++affine_vertices;mp_shade_apply_channels(&shade_plan,v.color,ras);}
#if defined(MP_CLAMPED_SHADE_TEST) || defined(MP_CLAMPED_SHADE)
        else if(!shade_clamped_disable&&clamped_plan.valid){
            ++shade_clamped_vertices;mp_clamped_apply(&clamped_plan,v.color,ras);
#ifdef MP_CLAMPED_SHADE_TEST
            if(shade_clamped_validate){float reference[4];shade_material(reference,ras);
                for(unsigned j=0;j<4;++j)if(!(fabsf(v.color[j]-reference[j])<=.00002f+.000002f*fabsf(reference[j])))
                    HSD_Panic(__FILE__,__LINE__,"Compiled clamped color differs from original TEV evaluation");
                ++shade_clamped_checks;}
#endif
        }
#endif
        else{++slow_vertices;shade_material(v.color,ras);}
    }
    if(ztexture[0]==GX_ZT_REPLACE&&ztexture[1]==GX_TF_Z8)v.pos[2]=0;
    /* GX cameras can draw into a sub-rectangle of the EFB. PICA uses one
     * screen-sized viewport, so apply the GX viewport in homogeneous space. */
    if(viewport[2]>0&&viewport[3]>0){
        v.pos[0]=v.pos[0]*(viewport[2]/640.f)+v.pos[3]*((2*viewport[0]+viewport[2]-640.f)/640.f);
        v.pos[1]=v.pos[1]*(viewport[3]/480.f)+v.pos[3]*((480.f-2*viewport[1]-viewport[3])/480.f);
        v.pos[2]=v.pos[2]*(viewport[5]-viewport[4])+v.pos[3]*(viewport[5]-1.f);
    }
    }
    /* CPU-transformed vertices (normal.w<0) keep their final coordinate. */
    if(texgen_raw&&v.normal[3]>=0){v.uv[0]=uv[0];v.uv[1]=uv[1];}else texture_coord(v.uv,uv,pos,normal,active_coord);
    float second_uv[2];if(layer_active){float raw[2]={0};
        if(layer_uv_attr==primary_uv_attr)memcpy(raw,uv,sizeof(raw));
        else if(layer_field.kind){const VertexField*f=&layer_field;const u8*p=bytes+f->offset;
            if(f->mode!=GX_DIRECT)p=f->array+(f->mode==GX_INDEX8?*p:short_be(p))*f->stride;
            mp_vertex_components(raw,p,f->type,f->count,f->scale);}
        texture_coord(second_uv,raw,pos,normal,layer_coord);
    }
    unsigned n=primitive_count++;
    if(expanded){
        RenderVertex quad[4];int emit=0;
        if(n&&(primitive==GX_LINESTRIP||(n&1))){
            float offset=tex_offsets[active_coord&7][0]?mp_tex_offset(line_offset):0;
            /* Expand in the original pixel scale, then restore the wider
             * projection; line thickness must not grow in expanded mode. */
            float scale=draw.screen_width/320.f;RenderVertex a=line_previous,b=v;
            a.pos[0]*=scale;b.pos[0]*=scale;
            emit=mp_expand_line(&a,&b,line_width,offset,quad);
            if(emit)for(unsigned i=0;i<4;++i)quad[i].pos[0]/=scale;
            expanded_lines+=emit;
        }
        line_previous=v;
        if(emit){
            if(batch_count+4>384||batch_index_count+6>1152)submit_batch(1);
            unsigned index=batch_count;memcpy(batch+index,quad,sizeof(quad));batch_count+=4;
            triangle(index,index+2,index+1);triangle(index+1,index+2,index+3);
        }
        return;
    }
    if(batch_count>=384||batch_index_count+6>1152){
        if(n&&primitive!=GX_POINTS){RenderVertex a=batch[first],b=batch[n>1?previous[0]:first],c=batch[previous[1]];
            float retained[3][2];if(layer_active){memcpy(retained[0],batch_layer_uv[first],8);memcpy(retained[1],batch_layer_uv[n>1?previous[0]:first],8);memcpy(retained[2],batch_layer_uv[previous[1]],8);}
            submit_batch(1);batch[0]=a;batch[1]=b;batch[2]=c;batch_count=3;first=0;previous[0]=1;previous[1]=2;
            if(layer_active)memcpy(batch_layer_uv,retained,sizeof(retained));
        }else submit_batch(1);
    }
    unsigned index=batch_count++;batch[index]=v;
    if(layer_active)memcpy(batch_layer_uv[index],second_uv,sizeof(second_uv));
    if(!n)first=index;
    switch(primitive){case GX_TRIANGLES:if(n%3==2)triangle(previous[0],previous[1],index);break;
    case GX_POINTS:batch_indices[batch_index_count++]=index;++expanded_points;break;
    case GX_TRIANGLESTRIP:if(n>=2){if(n&1)triangle(previous[1],previous[0],index);else triangle(previous[0],previous[1],index);}break;
    case GX_TRIANGLEFAN:if(n>=2)triangle(first,previous[1],index);break;
    case GX_QUADS:if(n%4==0)first=index;else if(n%4==2)triangle(first,previous[1],index);else if(n%4==3)triangle(first,previous[1],index);break;
    default:break;}
    previous[0]=previous[1];previous[1]=index;
}
/* HSD re-issues each material per DObj and draws its PObjs one list at a
 * time, often passing TEV registers through transient values on the way.
 * When the final material state equals the one last evaluated, reuse the TEV
 * scan, flat/layer/shield classification and compiled shade plan instead of
 * re-hashing the whole TEV configuration per draw. Setters advance
 * material_serial when a stored value changes, so an untouched state needs
 * no comparison at all. Only TEV rows below num_stages are read by this stage
 * (the layer and shield matchers require exactly four). Textures and TLUTs
 * matter only for layered/shield materials. Texture and coordinate
 * selections are restored only where the full evaluation assigns them;
 * otherwise GXSetTevOrder's side effect stands. */
typedef struct{u32 kind,legacy,stages,texgens,ind,clr[2],chan[6][6];GXColor material[2],ambient[2],tev[4],konst[4];} MaterialInputs;
static MaterialInputs material_inputs;
static u32 material_tev[16][30];
static GXTexObj material_textures[8];static GXTlutObj material_palettes[32];
static struct{u32 serial,valid,uses_textures,tex_assigned,layer_assigned,used_rgb,used_alpha,channels,texture,coord,layer_coord,layer,tint,overlay,light,overlay_stages,overlay_alpha;int flat;} material_cache;
unsigned material_fast_hits,material_fast_compares,material_fast_misses;
/* Development switches that change the evaluation. */
static unsigned material_legacy(void){return (shade_legacy_clamp!=0)|((mp_gx_overlay_disable!=0)<<1);}
static void material_capture(MaterialInputs*m,unsigned kind){
    m->kind=kind;m->legacy=material_legacy();m->stages=num_stages;m->texgens=texgens;m->ind=ind_count;
    m->clr[0]=descriptors[GX_VA_CLR0];m->clr[1]=descriptors[GX_VA_CLR1];memcpy(m->chan,channel_configuration,sizeof(m->chan));
    memcpy(m->material,material,sizeof(m->material));memcpy(m->ambient,ambient,sizeof(m->ambient));
    memcpy(m->tev,tev_color,sizeof(m->tev));memcpy(m->konst,konst_color,sizeof(m->konst));
}
static unsigned material_rows(void){return num_stages<16?num_stages:16;}
/* 1: the cached evaluation applies. 2: only colour registers changed on a
 * plain material (particles fade their TEV colours every primitive): keep
 * the TEV analysis and recompute just the colour-dependent shading. */
static int material_state_matches(unsigned kind){
    if(!material_cache.valid)return 0;
    if(material_cache.serial==material_serial&&material_inputs.kind==kind&&material_inputs.legacy==material_legacy()&&
       material_inputs.clr[0]==descriptors[GX_VA_CLR0]&&material_inputs.clr[1]==descriptors[GX_VA_CLR1])return 1;
    ++material_fast_compares;
    MaterialInputs now;memset(&now,0,sizeof(now));material_capture(&now,kind);
    if(memcmp(&now,&material_inputs,__builtin_offsetof(MaterialInputs,material)))return 0;
    if(mp_be_memcmp_block(tev_configuration,material_tev,material_rows()*sizeof(tev_configuration[0])))return 0;
    if(material_cache.uses_textures&&(memcmp(textures,material_textures,sizeof(textures))||memcmp(palettes,material_palettes,sizeof(palettes))))return 0;
    if(memcmp(&now.material,&material_inputs.material,sizeof(now)-__builtin_offsetof(MaterialInputs,material))){
        return material_cache.uses_textures||material_cache.layer||material_cache.tint?0:2;}
    material_cache.serial=material_serial;return 1;
}
static void material_save(unsigned kind,unsigned uses_textures,unsigned tex_assigned,unsigned layer_assigned){
    memset(&material_inputs,0,sizeof(material_inputs));material_capture(&material_inputs,kind);
    memcpy(material_tev,tev_configuration,material_rows()*sizeof(tev_configuration[0]));
    material_cache.uses_textures=uses_textures;
    if(uses_textures){memcpy(material_textures,textures,sizeof(textures));memcpy(material_palettes,palettes,sizeof(palettes));}
    material_cache.serial=material_serial;material_cache.valid=1;
    material_cache.tex_assigned=tex_assigned;material_cache.layer_assigned=layer_assigned;
    material_cache.used_rgb=texture_used_rgb;material_cache.used_alpha=texture_used_alpha;material_cache.channels=raster_channels;
    material_cache.texture=active_texture;material_cache.coord=active_coord;material_cache.layer_coord=layer_coord;
    material_cache.layer=layer_active;material_cache.tint=tint_active;material_cache.flat=flat_shading;
    material_cache.overlay=material_overlay;material_cache.light=material_light;
    material_cache.overlay_stages=overlay_stages;material_cache.overlay_alpha=overlay_alpha;
}
static void material_restore(void){
    texture_used_rgb=material_cache.used_rgb;texture_used_alpha=material_cache.used_alpha;raster_channels=material_cache.channels;
    if(material_cache.tex_assigned){active_texture=material_cache.texture;active_coord=material_cache.coord;}
    if(material_cache.layer_assigned)layer_coord=material_cache.layer_coord;
    layer_active=material_cache.layer;tint_active=material_cache.tint;flat_shading=material_cache.flat;
    material_overlay=material_cache.overlay;material_light=material_cache.light;
    overlay_stages=material_cache.overlay_stages;overlay_alpha=material_cache.overlay_alpha;
}
unsigned material_color_hits;
static void prepare_material(void);
volatile unsigned mp_gx_repeat_disable; /* Development comparison. */
unsigned mp_gx_repeated_primitives,mp_gx_flat_quads;
/* A fading particle's colour is new almost every time, so for a single-colour
 * material the evaluation itself is cheaper than looking it up, missing and
 * storing it. This is the evaluation prepare_material makes on a miss. */
static void prepare_color(void){
    if(!flat_shading||shade_validate||mp_gx_repeat_disable){prepare_material();return;}
    float zero[3]={0},ras[2][4]={{0}};
#if defined(MP_CLAMPED_SHADE_TEST) || defined(MP_CLAMPED_SHADE)
    clamped_plan.valid=0;
#endif
    overlay_select();
    raster_color(ras[0],material[0],zero,zero,0);
    if(raster_channels&2)raster_color(ras[1],material[1],zero,zero,1);
    shade_material(flat_color,ras);
}
static void material_recolor(unsigned kind){
    u32 measured=detail_begin(0);prepare_color();detail_end(0,measured);
    material_save(kind,0,material_cache.tex_assigned,0);
}
/* Development check: evaluate every fast-path hit fully and compare. */
volatile unsigned material_fast_validate;
unsigned material_fast_checks;
typedef struct{unsigned used_rgb,used_alpha,channels,texture,coord,layer_coord,layer,tint,overlay,light;int flat;float flat_color[4];MPShadePlan plan;MPTextureLayer texture_layer;
#if defined(MP_CLAMPED_SHADE_TEST) || defined(MP_CLAMPED_SHADE)
    MPClampedPlan clamped;
#endif
} MaterialOutputs;
static void material_outputs(MaterialOutputs*o){
    memset(o,0,sizeof(*o));
    o->used_rgb=texture_used_rgb;o->used_alpha=texture_used_alpha;o->channels=raster_channels;o->texture=active_texture;o->coord=active_coord;
    o->overlay=material_overlay;o->light=material_light;o->layer_coord=layer_coord;o->layer=layer_active;o->tint=tint_active;o->flat=flat_shading;memcpy(o->flat_color,flat_color,16);
    memcpy(&o->plan,&shade_plan,sizeof(shade_plan));memcpy(&o->texture_layer,&texture_layer,sizeof(texture_layer));
#if defined(MP_CLAMPED_SHADE_TEST) || defined(MP_CLAMPED_SHADE)
    o->clamped.valid=clamped_plan.valid;if(clamped_plan.valid)memcpy(&o->clamped,&clamped_plan,sizeof(clamped_plan));
#endif
}
static void material_validate(const MaterialOutputs*expected){
    MaterialOutputs fresh;material_outputs(&fresh);
    if(memcmp(&fresh,expected,sizeof(fresh)))HSD_Panic(__FILE__,__LINE__,"Material fast path differs from fresh evaluation");
    ++material_fast_checks;
}
/* Particles arrive as long runs of small quads whose state is the previous
 * quad's, apart from a colour. `repeat` holds everything the setup of a merged
 * primitive reads; while it still holds, the pending batch, the vertex layout
 * and the material are already right and only a changed colour is evaluated.
 * State that is missing here flushes the batch when it changes. */
typedef struct {
    u32 structure,layout,texture,color_update,alpha_update,pixel_format,point_size,point_offset,tex_offset,num_chans,legacy;
    GXVtxFmt format;GXAttrType descriptors[26];DrawState draw;
} RepeatState;
static RepeatState repeat;static u32 repeat_serial;static int repeat_flat;
static MPFlatPlan flat_plan;static unsigned flat_texture_matrix;
static int words_equal(const void*a,const void*b,unsigned n){
    const u32*x=a,*y=b;for(n/=4;n;--n)if(*x++!=*y++)return 0;return 1;}
_Static_assert(!(sizeof(descriptors)&3)&&!(sizeof(DrawState)&3),"Compared by words");
static int repeat_state_holds(GXVtxFmt fmt){
    return repeat.structure==material_serial-color_serial&&repeat.layout==layout_serial&&repeat.format==fmt&&
        (material_cache.tex_assigned||repeat.texture==active_texture)&&repeat.color_update==color_update&&repeat.alpha_update==alpha_update&&
        repeat.pixel_format==pixel_format&&repeat.point_size==point_size&&repeat.point_offset==point_offset&&
        repeat.tex_offset==tex_offsets[active_coord&7][1]&&repeat.num_chans==num_chans&&repeat.legacy==shade_legacy_clamp&&
        words_equal(repeat.descriptors,descriptors,sizeof(descriptors))&&words_equal(&repeat.draw,&draw,sizeof(draw));
}
/* Whether the vertex loop in flat_quads.h covers this primitive's layout. */
static int flat_plan_build(void){
    if(!flat_shading||layer_active||tint_active||field_count!=2||fields[0].kind!=GX_VA_POS||fields[1].kind!=primary_uv_attr)return 0;
    const u32*gen=texgen_configuration[active_coord&7];
    if(gen[0]!=GX_TG_MTX2x4||gen[1]<GX_TG_TEX0||gen[1]>GX_TG_TEX7||gen[3]||(gen[4]!=GX_PTIDENTITY&&gen[4]/3<64))return 0;
    for(unsigned i=0;i<2;++i){const VertexField*f=&fields[i];
        if(f->mode!=GX_DIRECT&&f->mode!=GX_INDEX8)return 0;
        *(i?&flat_plan.uv:&flat_plan.pos)=(MPFlatField){f->offset,f->mode,f->type,f->count,f->stride,f->scale,f->array};}
    flat_plan.stride=vertex_bytes;flat_texture_matrix=gen[2]!=GX_IDENTITY&&gen[2]/3<64?gen[2]:~0u;
    return 1;
}
_Static_assert(GX_INDEX8==MP_FLAT_INDEX8,"Flat quad attribute mode");
static void repeat_save(GXVtxFmt fmt){
    repeat=(RepeatState){.structure=material_serial-color_serial,.layout=layout_serial,.texture=active_texture,.color_update=color_update,
        .alpha_update=alpha_update,.pixel_format=pixel_format,.point_size=point_size,.point_offset=point_offset,
        .tex_offset=tex_offsets[active_coord&7][1],.num_chans=num_chans,.legacy=shade_legacy_clamp,.format=fmt,.draw=draw};
    memcpy(repeat.descriptors,descriptors,sizeof(descriptors));
    repeat_serial=material_serial;repeat_flat=flat_plan_build();
}
/* The colour registers of the last evaluation, when only those changed. */
static void repeat_recolor(void){
    MaterialInputs*m=&material_inputs;
    if(!words_equal(m->material,material,sizeof(material))||!words_equal(m->ambient,ambient,sizeof(ambient))||
       !words_equal(m->tev,tev_color,sizeof(tev_color))||!words_equal(m->konst,konst_color,sizeof(konst_color))){
        prepare_color();++material_color_hits;
        material_cache.overlay=material_overlay;material_cache.light=material_light;
        material_cache.overlay_stages=overlay_stages;material_cache.overlay_alpha=overlay_alpha;
        /* The combiner's constants belong to the draw, not to its vertices. */
        if(material_overlay!=pending_draw.overlay||material_light!=pending_draw.light){
            submit_batch(1);pending_draw.overlay=material_overlay;pending_draw.light=material_light;}
        memcpy(m->material,material,sizeof(material));memcpy(m->ambient,ambient,sizeof(ambient));
        memcpy(m->tev,tev_color,sizeof(tev_color));memcpy(m->konst,konst_color,sizeof(konst_color));
    }
    material_cache.serial=repeat_serial=material_serial;
}
/* A whole quad primitive at once. Falls back when the batch must be split. */
static int flat_quads(const u8*bytes,unsigned n){
    if(!repeat_flat||!pending_open||primitive!=GX_QUADS||primitive_count||n!=remaining||(n&3)||mp_gx_repeat_disable||
       batch_count+n>384||batch_index_count+n/4*6>1152||(ztexture[0]==GX_ZT_REPLACE&&ztexture[1]==GX_TF_Z8))return 0;
    geometry_cancel();
    MPFlatPlan*p=&flat_plan;mp_flat_viewport(p,viewport);
    p->model=(const float(*)[4])position_mtx[(current_mtx/3)&63];p->projection=(const float(*)[4])projection;
    p->texture=flat_texture_matrix==~0u?NULL:(const float(*)[4])(flat_texture_matrix<30?position_mtx:texture_mtx)[flat_texture_matrix/3];
    memcpy(p->color,flat_color,sizeof(flat_color));
    mp_flat_vertices(p,bytes,n,batch+batch_count);
    for(unsigned i=0;i<n;i+=4){unsigned v=batch_count+i;triangle(v,v+1,v+2);triangle(v,v+2,v+3);first=v;}
    batch_count+=n;primitive_count=n;previous[0]=batch_count-2;previous[1]=batch_count-1;
    flat_vertices+=n;mp_gx_flat_quads+=n/4;return 1;
}
void GXBegin(GXPrimitive type,GXVtxFmt fmt,u16 nverts)
{
    unsigned points=type==GX_POINTS,lines=type==GX_LINES||type==GX_LINESTRIP;
    if(points!=batch_points||lines!=batch_lines){flush();batch_points=points;batch_lines=lines;}
    primitive_vertices[(type>>3)&7]+=nverts;
    if(type==GX_POINTS){unsigned caller=(unsigned)__builtin_return_address(0);for(unsigned i=0;i<16;++i)if(!point_callers[i][0]||point_callers[i][0]==caller){point_callers[i][0]=caller;point_callers[i][1]+=nverts;break;}}
    /* A supported display list contains only primitive commands. Its state
     * and matrix palette stay fixed, so adjoining strips can share a batch. */
    if(reuse_list_state&&fmt==vertex_format){primitive=type;remaining=nverts;primitive_count=0;fifo_size=0;return;}
    unsigned merge=!list_depth&&!points&&!lines&&nverts<=MERGE_VERTICES&&!mp_gx_merge_disable;
    /* Merging resolves vertices on the CPU. That suits unlit particles and
     * sprites; per-vertex lighting (credits text, lit effects) costs more on
     * the CPU than a separate GPU-shaded draw. */
    if(merge&&(channel_configuration[GX_COLOR0][0]||channel_configuration[GX_ALPHA0][0]||
       (num_chans>1&&(channel_configuration[GX_COLOR1][0]||channel_configuration[GX_ALPHA1][0]))))merge=0;
    if(!merge)flush();
    if(merge&&pending_open&&batch_index_count&&!material_fast_validate&&!mp_gx_repeat_disable){
        if(repeat_state_holds(fmt)){
            material_restore();
            u32 started=profile_begin_sequence++%PROFILE_PERIOD?0:mp_platform_ticks();
            if(repeat_serial!=material_serial)repeat_recolor();
            fallback_vertices[8]+=nverts;++mp_gx_merged_primitives;++mp_gx_repeated_primitives;
            primitive=type;remaining=nverts;primitive_count=0;fifo_size=0;
            if(started)profile_begin+=(mp_platform_ticks()-started)*PROFILE_PERIOD;
            return;
        }
    }
    u32 begin_start=profile_begin_sequence++%PROFILE_PERIOD?0:mp_platform_ticks();
    unsigned kind=points|(lines<<1);
    int fast=material_state_matches(kind);
    MaterialOutputs expected;int validating=0;
    if(fast&&material_fast_validate){material_restore();if(fast==2)material_recolor(kind);material_outputs(&expected);fast=0;validating=1;}
    if(fast==1){material_restore();++material_fast_hits;}
    else if(fast==2){material_restore();material_recolor(kind);++material_color_hits;}
    else{
    texture_used_rgb=texture_used_alpha=0;raster_channels=1;int selected=-1;
    for(unsigned i=0;i<num_stages&&i<16;++i){u32*s=tev_configuration[i];
        for(int k=3;k<=6;++k)if(s[k]==8||s[k]==9){texture_used_rgb=1;if(selected<2&&s[1]<8){int priority=s[k]==8?2:1;if(priority>selected){active_texture=s[1];active_coord=s[0];selected=priority;}}}
        for(int k=7;k<=10;++k)if(s[k]==4){texture_used_alpha=1;if(selected<0&&s[1]<8){active_texture=s[1];active_coord=s[0];selected=0;}}
        if(s[2]<6){for(int k=3;k<=6;++k)if(s[k]==10||s[k]==11)raster_channels|=1u<<(s[2]&1);
            for(int k=7;k<=10;++k)if(s[k]==5)raster_channels|=1u<<(s[2]&1);}
    }
    flat_shading=!channel_configuration[GX_COLOR0][0]&&!channel_configuration[GX_ALPHA0][0]&&
        (!descriptors[GX_VA_CLR0]||(channel_configuration[GX_COLOR0][2]==GX_SRC_REG&&channel_configuration[GX_ALPHA0][2]==GX_SRC_REG));
    if(raster_channels&2)flat_shading=flat_shading&&!channel_configuration[GX_COLOR1][0]&&!channel_configuration[GX_ALPHA1][0]&&
        (!descriptors[GX_VA_CLR1]||(channel_configuration[GX_COLOR1][2]==GX_SRC_REG&&channel_configuration[GX_ALPHA1][2]==GX_SRC_REG));
    layer_active=!points&&!lines&&!ind_count&&mp_layered_material(tev_configuration,num_stages)&&
        tev_configuration[1][0]<texgens&&tev_configuration[2][0]<texgens;
    unsigned layered=layer_active;
    if(layer_active){active_texture=tev_configuration[1][1];active_coord=tev_configuration[1][0];layer_coord=tev_configuration[2][0];}
    unsigned shield=!points&&!lines&&!ind_count?mp_shield_material(tev_configuration,num_stages):0;
    if(shield&&(tev_configuration[1][0]>=texgens||(shield==MP_FRAGMENT_SHIELD_START&&tev_configuration[2][0]>=texgens)))shield=0;
    tint_active=shield==MP_FRAGMENT_TINT;
    unsigned decal=!layered&&!shield&&!points&&!lines&&!ind_count&&mp_cursor_material(tev_configuration,num_stages)&&
        tev_configuration[0][0]<texgens&&tev_configuration[1][0]<texgens;
    unsigned mask=!layered&&!shield&&!decal&&!points&&!lines&&!ind_count&&mp_mask_material(tev_configuration,num_stages)&&
        tev_configuration[0][0]<texgens;
    unsigned raster_decal=!layered&&!shield&&!decal&&!mask&&!points&&!lines&&!ind_count&&mp_decal_material(tev_configuration,num_stages)&&
        tev_configuration[0][0]<texgens&&tev_configuration[1][0]<texgens;
    u32 measured=detail_begin(0);
    overlay_reset(); /* Set again by ordinary materials. */
    if(shield){layer_active=shield==MP_FRAGMENT_SHIELD_START;prepare_shield_material(shield);}
    else if(decal){layer_active=1;prepare_cursor_material();}
    else if(mask){tint_active=1;prepare_mask_material();}
    else if(raster_decal){layer_active=1;prepare_decal_material();}
    else if(layer_active)prepare_layered_material();else prepare_material();detail_end(0,measured);
    material_save(kind,layered||shield||decal||mask||raster_decal,selected>=0||layered||shield||decal||mask||raster_decal,layered||shield==MP_FRAGMENT_SHIELD_START||decal||raster_decal);++material_fast_misses;
    if(validating)material_validate(&expected);
    }
    /* Layered, shield, decal and mask materials keep their GPU combiner path. */
    if(merge&&(layer_active||tint_active)){merge=0;flush();}
    u32 measured=detail_begin(1);gpu_shading=merge?0:prepare_gpu_shading();detail_end(1,measured);draw.gpu=gpu_shading?(u32)&gpu_uniforms:0;
    if(merge){
        DrawState d;resolve_draw(&d,0);
        if(pending_open&&batch_index_count&&!memcmp(&d,&pending_draw,sizeof(d)))++mp_gx_merged_primitives;
        else{flush();pending_draw=d;pending_open=!d.layer;}
    }
    texgen_raw=gpu_shading&&!layer_active&&!tint_active&&texgens&&(texture_used_rgb||texture_used_alpha)&&!mp_gx_texgen_raw_disable?
        texgen_renderer(active_coord,&gpu_uniforms):0;
    gpu_uniforms.texgen_mode=texgen_raw;
    if(!gpu_shading)fallback_vertices[merge?8:gpu_reject_reason<8?gpu_reject_reason:0]+=nverts;
    if(!gpu_shading&&nverts>mp_fallback_vertex_count){
        mp_fallback_vertex_count=nverts;mp_fallback_reason=gpu_reject_reason;mp_fallback_stages=num_stages;
        memcpy(mp_fallback_tev,tev_configuration,sizeof(mp_fallback_tev));
        memcpy(mp_fallback_colors,tev_color,16);memcpy(mp_fallback_konst,konst_color,16);
        for(unsigned ch=0;ch<2;++ch){u32*a=channel_configuration[GX_ALPHA0+ch];
            mp_fallback_alpha[ch]=!a[0]&&(a[2]==GX_SRC_REG||!descriptors[GX_VA_CLR0+ch])?material[ch].a/255.f:-1;}
    }
    primitive=type;vertex_format=fmt;remaining=nverts;primitive_count=0;fifo_size=0;vertex_bytes=0;field_count=0;
    unsigned src=texgen_configuration[active_coord&7][1];
    unsigned uv_attr=src>=GX_TG_TEX0&&src<=GX_TG_TEX7?GX_VA_TEX0+src-GX_TG_TEX0:GX_VA_TEX0;
    primary_uv_attr=uv_attr;layer_field.kind=0;
    if(layer_active){unsigned source=texgen_configuration[layer_coord][1];layer_uv_attr=source>=GX_TG_TEX0&&source<=GX_TG_TEX7?GX_VA_TEX0+source-GX_TG_TEX0:GX_VA_TEX0;}
    for(unsigned a=0;a<=GX_VA_TEX7;++a)if(descriptors[a]){
        Format f=formats[fmt][a];unsigned n=descriptors[a]==GX_DIRECT?direct_size(a,f):descriptors[a]==GX_INDEX8?1:2;
        if(a==GX_VA_NRM&&f.count==GX_NRM_NBT3&&descriptors[a]!=GX_DIRECT)n*=3;
        if(layer_active&&a==layer_uv_attr&&a!=uv_attr){
            if(descriptors[a]!=GX_DIRECT&&!arrays[a])HSD_Panic(__FILE__,__LINE__,"GX second texture attribute has no array");
            layer_field=(VertexField){a,vertex_bytes,descriptors[a],f.type,component_count(a,f),strides[a],1.f/(float)(1u<<f.frac),arrays[a]};
        }
        if(a==GX_VA_PNMTXIDX||a==GX_VA_POS||a==GX_VA_NRM||a==GX_VA_CLR0||a==GX_VA_CLR1||a==uv_attr){
            unsigned i=field_count++,frac=a==GX_VA_NRM?(f.type==GX_S8?6:f.type==GX_S16?14:f.frac):f.frac;
            if(descriptors[a]!=GX_DIRECT&&!arrays[a])HSD_Panic(__FILE__,__LINE__,"GX indexed attribute has no array");
            fields[i].kind=a;fields[i].offset=vertex_bytes;fields[i].mode=descriptors[a];fields[i].type=f.type;
            fields[i].count=a==GX_VA_NRM?3:component_count(a,f);fields[i].stride=strides[a];
            fields[i].scale=1.f/(float)(1u<<frac);fields[i].array=arrays[a];
        }
        vertex_bytes+=n;
    }
    if(vertex_bytes>sizeof(fifo)||!vertex_bytes)HSD_Panic(__FILE__,__LINE__,"Invalid GX vertex stride");
    if(merge&&pending_open)repeat_save(fmt);
    if(begin_start)profile_begin+=(mp_platform_ticks()-begin_start)*PROFILE_PERIOD;
}
static void write_byte(u8 x){if(!remaining)HSD_Panic(__FILE__,__LINE__,"GX FIFO write outside primitive");fifo[fifo_size++]=x;if(fifo_size==vertex_bytes){vertex(fifo);fifo_size=0;if(!--remaining&&!pending_open)flush();}}
/* Translator replay of recorded immediate vertex bytes: whole vertices are
 * decoded in place, partial ones through the staging buffer. */
void mp_gxr_write_bytes(const u8*b,unsigned n){
    u32 start=profile_bytes_sequence++%PROFILE_PERIOD?0:mp_platform_ticks();
    while(n){
        if(!remaining)HSD_Panic(__FILE__,__LINE__,"GX FIFO write outside primitive");
        if(!fifo_size&&n>=remaining*vertex_bytes){unsigned whole=remaining*vertex_bytes;
            if(flat_quads(b,remaining)){b+=whole;n-=whole;remaining=0;continue;}}
        unsigned take=vertex_bytes-fifo_size;if(take>n)take=n;
        if(!fifo_size&&take==vertex_bytes)vertex(b);
        else{memcpy(fifo+fifo_size,b,take);fifo_size+=take;if(fifo_size<vertex_bytes){b+=take;n-=take;continue;}vertex(fifo);}
        fifo_size=0;b+=take;n-=take;
        if(!--remaining&&!pending_open)flush();
    }
    if(start)profile_vertices+=(mp_platform_ticks()-start)*PROFILE_PERIOD;
}
void mp_gx_write_u8(u8 x){write_byte(x);}void mp_gx_write_s8(s8 x){write_byte(x);}
void mp_gx_write_u16(u16 x){write_byte(x>>8);write_byte(x);}void mp_gx_write_s16(s16 x){mp_gx_write_u16(x);}
void mp_gx_write_u32(u32 x){write_byte(x>>24);write_byte(x>>16);write_byte(x>>8);write_byte(x);}void mp_gx_write_s32(s32 x){mp_gx_write_u32(x);}
void mp_gx_write_f32(float x){union{float f;u32 u;}v={x};mp_gx_write_u32(v.u);}
void mp_gx_write_u64(u64 x){mp_gx_write_u32(x>>32);mp_gx_write_u32(x);}void mp_gx_write_s64(s64 x){mp_gx_write_u64(x);}
void mp_gx_write_f64(double x){union{double f;u64 u;}v={x};mp_gx_write_u64(v.u);}
#ifdef MP_RENDER_REWORK_TEST
volatile unsigned geometry_early_disable,geometry_early_validate;
unsigned geometry_early_checks;
#else
#define geometry_early_disable 0
#endif
unsigned geometry_early_attempts,geometry_early_rejected;
/* Bounds need position/index layout only. Other attributes still determine
 * byte offsets and stride; changes to either invalidate this fast rejection.
 * This does not reuse colors, materials, textures, or render state. */
static int geometry_position_layout(const GeometryCache*e,unsigned fmt){
    unsigned offset=0,matched=0;
    for(unsigned a=0;a<=GX_VA_TEX7;++a)if(descriptors[a]){
        Format f=formats[fmt][a];unsigned n=descriptors[a]==GX_DIRECT?direct_size(a,f):descriptors[a]==GX_INDEX8?1:2;
        if(a==GX_VA_NRM&&f.count==GX_NRM_NBT3&&descriptors[a]!=GX_DIRECT)n*=3;
        if(a==GX_VA_POS||a==GX_VA_PNMTXIDX){
            const VertexField*field=NULL;for(unsigned i=0;i<e->key.count;++i)if(e->key.fields[i].kind==a){field=&e->key.fields[i];break;}
            if(!field||field->offset!=offset||field->mode!=descriptors[a]||field->type!=(unsigned)f.type||
               field->count!=component_count(a,f)||field->stride!=strides[a]||field->array!=arrays[a]||
               field->scale!=1.f/(float)(1u<<f.frac))return 0;
            matched|=a==GX_VA_POS?1:2;
        }
        offset+=n;
    }
    if(!(matched&1)||offset!=e->key.stride)return 0;
    for(unsigned i=0;i<e->key.count;++i)if(e->key.fields[i].kind==GX_VA_PNMTXIDX&&!(matched&2))return 0;
    return 1;
}
static int geometry_early_outside(const void*list,unsigned bytes){
    if(geometry_early_disable||!mp_geometry_cull||gpu_disable||geometry_validate||bytes<3)return 0;
    const u8*p=list,*end=p+bytes;while(p<end&&!*p)++p;if(end-p<3||!(*p&0x80))return 0;
    GeometryCache*set=geometry_set(list),*e=NULL;
    for(unsigned i=0;i<GEOMETRY_WAYS;++i)if(set[i].list==list&&set[i].bytes==bytes){e=&set[i];break;}
    if(!e||!e->first||!e->early_hint)return 0;
    for(GeometryChunk*c=e->first;c;c=c->next)if(c->points||c->bounds.row<0)return 0;
    ++geometry_early_attempts;
    if(!geometry_position_layout(e,*p&7)||!source_valid(e->source[0]))return 0;
    for(unsigned i=0;i<e->key.count;++i)if((e->key.fields[i].kind==GX_VA_POS||e->key.fields[i].kind==GX_VA_PNMTXIDX)&&!source_valid(e->source[i+1]))return 0;
    /* Same arithmetic as prepare_gpu_shading, with only position/XYW rows.
     * Normal, lighting and depth rows cannot affect this side-plane test. */
    static MPGPUUniforms clip;float(*u)[4]=clip.value;
    if(descriptors[GX_VA_PNMTXIDX])memcpy(u+MP_GPU_POS,position_mtx,30*16);
    else memcpy(u+MP_GPU_POS,position_mtx[(current_mtx/3)&63],3*16);
    float sx=1,sy=1,ox=0,oy=0;
    if(viewport[2]>0&&viewport[3]>0){sx=viewport[2]/640.f;sy=viewport[3]/480.f;
        ox=(2*viewport[0]+viewport[2]-640.f)/640.f;oy=(480.f-2*viewport[1]-viewport[3])/480.f;}
    for(unsigned j=0;j<4;++j){u[MP_GPU_PROJECTION][j]=projection[1][j]*sy+projection[3][j]*oy;
        u[MP_GPU_PROJECTION+1][j]=-projection[0][j]*sx-projection[3][j]*ox;u[MP_GPU_PROJECTION+3][j]=projection[3][j];}
    float strength=draw.convergence>0?mp_gx_stereo_depth*MP_STEREO_PIXELS_PER_SLIDER/draw.screen_width:0;
    for(GeometryChunk*c=e->first;c;c=c->next)if(!geometry_outside(&c->bounds,&clip,strength,draw.convergence))return 0;
    return 1;
}
static void call_display_list(void*list,u32 nbytes);
void GXCallDisplayList(void*list,u32 nbytes){flush();++list_depth;call_display_list(list,nbytes);--list_depth;}
static void call_display_list(void*list,u32 nbytes){
    const u8*p=list,*end=p+nbytes;reuse_list_state=0;unsigned initial_format=~0u;
    /* GX work used to defer cooperative sound/pad interrupts until most of
     * the frame had been decoded. Service them between lists, at most once
     * per millisecond, so audio is not starved by an expensive stage draw.
     * The clock is read on sampled lists only; a heavy frame has hundreds. */
    u32 profile_start=0;
    if(!(profile_list_sequence++%PROFILE_PERIOD)){profile_start=mp_platform_ticks();
        static u32 last_poll;if(!mp_gx_async&&(u32)(profile_start-last_poll)>=40500){extern void mp_engine_poll(void);last_poll=profile_start;mp_engine_poll();}}
    if(GHOST_CHECKS(ghost)&&check_spent+check_ticks()>CHECK_TICKS){
        flush();remaining=0;++mp_gx_checks_missed[ghost>>MP_DRAW_GHOST_CHECK_SLOT&15];return;}
    /* What is prepared off screen will be wanted once the camera turns. */
    unsigned cull=(ghost&MP_DRAW_GHOST)!=MP_DRAW_GHOST_PREPARE&&!still_recording,early=cull&&!mp_gx_list_uncached&&geometry_early_outside(list,nbytes);
#ifdef MP_RENDER_REWORK_TEST
    if(early&&!geometry_early_validate)
#else
    if(early)
#endif
    {flush();remaining=0;++geometry_early_rejected;if(profile_start)profile_lists+=(mp_platform_ticks()-profile_start)*PROFILE_PERIOD;return;}
    while(p<end){unsigned op=*p++;if(!op)continue;
        if((op&0x80)==0)HSD_Panic(__FILE__,__LINE__,"Unsupported GX display-list command");
        if(end-p<2)HSD_Panic(__FILE__,__LINE__,"Truncated GX primitive");unsigned n=short_be(p);p+=2;
        if(initial_format!=~0u&&(op&7)!=initial_format)geometry_cancel();
        GXBegin(op&0xf8,op&7,n);
        if(initial_format==~0u){initial_format=op&7;
            if(gpu_shading&&!layer_active&&!mp_gx_list_uncached){u32 measured=detail_begin(2);GeometryKey key;geometry_key(&key);GeometryCache*e=geometry_find(list,nbytes,&key);detail_end(2,measured);
                if(e){
#ifdef MP_RENDER_REWORK_TEST
                    if(early&&geometry_early_validate){
                        float strength=draw.convergence>0?mp_gx_stereo_depth*MP_STEREO_PIXELS_PER_SLIDER/draw.screen_width:0;
                        for(GeometryChunk*c=e->first;c;c=c->next)if(c->points||c->bounds.row<0||!mp_bounds_outside_stereo(&c->bounds,&gpu_uniforms,strength,draw.convergence))
                            HSD_Panic(__FILE__,__LINE__,"Early visibility disagrees with prepared draw");
                        ++geometry_early_checks;
                    }
#endif
                    if(geometry_validate){geometry_check=e->first;geometry_checking=1;}
                    else {unsigned visible=0;for(GeometryChunk*c=e->first;c;c=c->next){
                            if(mp_geometry_cull&&cull&&!c->points&&c->bounds.row>=0){++mp_geometry_cull_checks;
                                float strength=draw.convergence>0?mp_gx_stereo_depth*MP_STEREO_PIXELS_PER_SLIDER/draw.screen_width:0;
                                if(geometry_outside(&c->bounds,&gpu_uniforms,strength,draw.convergence)){++mp_geometry_cull_draws;mp_geometry_cull_vertices+=c->count;continue;}}
                            ++visible;const RenderVertex*v=(const void*)(c+1);submit_geometry(v,c->count,(const void*)(v+c->count),c->indices,c->id,c->points);}
                        e->early_hint=!visible;remaining=0;reuse_list_state=0;if(profile_start)profile_lists+=(mp_platform_ticks()-profile_start)*PROFILE_PERIOD;return;}
                }else geometry_start(list,nbytes,&key);
            }
        }
        if((op&0xf8)==GX_POINTS){point_list[0]=(u32)list;point_list[1]=nbytes;point_list[2]=p-(const u8*)list-3;point_list[3]=n;point_list[4]=vertex_bytes;}
        reuse_list_state=1;if((size_t)(end-p)<n*vertex_bytes)HSD_Panic(__FILE__,__LINE__,"Truncated GX vertex data");
        while(n--){vertex(p);p+=vertex_bytes;}remaining=0;
    }
    flush();if(geometry_check)HSD_Panic(__FILE__,__LINE__,"Cached geometry has extra batches");geometry_checking=0;
    geometry_finish();reuse_list_state=0;if(profile_start)profile_lists+=(mp_platform_ticks()-profile_start)*PROFILE_PERIOD;
}
void GXClearVtxDesc(void){memset(descriptors,0,sizeof(descriptors));}
void GXSetVtxDesc(GXAttr a,GXAttrType t){if(a==GX_VA_NBT)a=GX_VA_NRM;if(a<26)descriptors[a]=t;}
void GXSetVtxAttrFmt(GXVtxFmt f,GXAttr a,GXCompCnt c,GXCompType t,u8 frac){if(a==GX_VA_NBT)a=GX_VA_NRM;if(a<26&&f<8){Format*o=&formats[f][a];if(o->count!=c||o->type!=t||o->frac!=frac){*o=(Format){c,t,frac};++layout_serial;}}}
void GXSetArray(GXAttr a,const void*p,u8 stride){if(a==GX_VA_NBT)a=GX_VA_NRM;if(a<26&&(arrays[a]!=p||strides[a]!=stride)){arrays[a]=p;strides[a]=stride;++layout_serial;}}
void GXSetCurrentMtx(u32 id){current_mtx=id;}
void GXLoadPosMtxImm(Mtx m,u32 id){if(id/3<64)memcpy(position_mtx[id/3],m,sizeof(Mtx));}
void GXLoadNrmMtxImm(Mtx m,u32 id){if(id/3<64)memcpy(normal_mtx[id/3],m,sizeof(Mtx));}
void GXLoadTexMtxImm(f32 m[][4],u32 id,GXTexMtxType type){if(id/3<64)memcpy(texture_mtx[id/3],m,type==GX_MTX2x4?32:48);}
void GXSetProjection(Mtx44 m,GXProjectionType type){memcpy(projection,m,sizeof(projection));projection_type=type;}
void GXGetProjectionv(float*p){p[0]=projection_type;p[1]=projection[0][0];p[2]=projection_type==GX_PERSPECTIVE?projection[0][2]:projection[0][3];p[3]=projection[1][1];p[4]=projection_type==GX_PERSPECTIVE?projection[1][2]:projection[1][3];p[5]=projection[2][2];p[6]=projection[2][3];}
void GXSetProjectionv(float*p){memset(projection,0,sizeof(projection));projection_type=p[0];projection[0][0]=p[1];projection[1][1]=p[3];projection[2][2]=p[5];projection[2][3]=p[6];if(projection_type==GX_PERSPECTIVE){projection[0][2]=p[2];projection[1][2]=p[4];projection[3][2]=-1;}else{projection[0][3]=p[2];projection[1][3]=p[4];projection[3][3]=1;}}
void GXSetViewport(float x,float y,float w,float h,float n,float f){viewport[0]=x;viewport[1]=y;viewport[2]=w;viewport[3]=h;viewport[4]=n;viewport[5]=f;}
void GXSetViewportJitter(float x,float y,float w,float h,float n,float f,u32 field){(void)field;GXSetViewport(x,y,w,h,n,f);}
void GXSetScissor(u32 x,u32 y,u32 w,u32 h){scissor[0]=x;scissor[1]=y;scissor[2]=w;scissor[3]=h;memcpy(draw.scissor,scissor,sizeof(scissor));}
void GXSetCullMode(GXCullMode mode){draw.cull=mode;}
void GXSetZMode(GXBool enable,GXCompare func,GXBool update){draw.depth_test=enable;draw.depth_func=func;draw.depth_write=update;}
void GXSetBlendMode(GXBlendMode type,GXBlendFactor src,GXBlendFactor dst,GXLogicOp op){draw.blend=type|(op<<8);draw.src=src;draw.dst=dst;}
static void channel_color(GXColor *table,GXChannelID chan,GXColor c){GXColor*dst=&table[chan&1];if(chan<2){dst->r=c.r;dst->g=c.g;dst->b=c.b;}else if(chan<4)dst->a=c.a;else *dst=c;}
void GXSetChanMatColor(GXChannelID chan,GXColor c){GXColor old[2];memcpy(old,material,sizeof(old));channel_color(material,chan,c);if(memcmp(old,material,sizeof(old))){++material_serial;++color_serial;}}
void GXSetChanAmbColor(GXChannelID chan,GXColor c){GXColor old[2];memcpy(old,ambient,sizeof(old));channel_color(ambient,chan,c);if(memcmp(old,ambient,sizeof(old))){++material_serial;++color_serial;}}
void GXSetChanCtrl(GXChannelID chan,GXBool en,GXColorSrc a,GXColorSrc m,u32 mask,GXDiffuseFn diff,GXAttnFn attn){if(chan<6){u32 value[]={en,a,m,mask,attn==GX_AF_SPEC?GX_DF_NONE:diff,attn};if(chan>=GX_COLOR0A0){if(memcmp(channel_configuration[chan&1],value,sizeof(value))||memcmp(channel_configuration[2+(chan&1)],value,sizeof(value))){memcpy(channel_configuration[chan&1],value,sizeof(value));memcpy(channel_configuration[2+(chan&1)],value,sizeof(value));++material_serial;}}else if(memcmp(channel_configuration[chan],value,sizeof(value))){memcpy(channel_configuration[chan],value,sizeof(value));++material_serial;}}}
void GXSetNumChans(u8 n){num_chans=n;}
void GXSetNumTexGens(u8 n){MATERIAL_STORE(texgens,n);}
void GXSetNumTevStages(u8 n){MATERIAL_STORE(num_stages,n);}
void GXSetTexCoordGen2(GXTexCoordID id,GXTexGenType func,GXTexGenSrc src,u32 mtx,GXBool norm,u32 post){if(id<8){u32*v=texgen_configuration[id];if(v[0]!=(u32)func||v[1]!=(u32)src||v[2]!=mtx||v[3]!=norm||v[4]!=post){v[0]=func;v[1]=src;v[2]=mtx;v[3]=norm;v[4]=post;++layout_serial;}}}
void GXSetTevOrder(GXTevStageID s,GXTexCoordID coord,GXTexMapID map,GXChannelID color){u32*v=tev_configuration[s&15];MATERIAL_STORE(v[0],coord);MATERIAL_STORE(v[1],map);MATERIAL_STORE(v[2],color);if(map<8)active_texture=map;}
void GXSetTevColorIn(GXTevStageID s,GXTevColorArg a,GXTevColorArg b,GXTevColorArg c,GXTevColorArg d){u32*v=tev_configuration[s&15];MATERIAL_STORE(v[3],a);MATERIAL_STORE(v[4],b);MATERIAL_STORE(v[5],c);MATERIAL_STORE(v[6],d);}
void GXSetTevAlphaIn(GXTevStageID s,GXTevAlphaArg a,GXTevAlphaArg b,GXTevAlphaArg c,GXTevAlphaArg d){u32*v=tev_configuration[s&15];MATERIAL_STORE(v[7],a);MATERIAL_STORE(v[8],b);MATERIAL_STORE(v[9],c);MATERIAL_STORE(v[10],d);}
void GXSetTevColorOp(GXTevStageID s,GXTevOp op,GXTevBias bias,GXTevScale scale,GXBool clamp,GXTevRegID out){u32*v=tev_configuration[s&15];MATERIAL_STORE(v[11],op);MATERIAL_STORE(v[12],bias);MATERIAL_STORE(v[13],scale);MATERIAL_STORE(v[14],clamp);MATERIAL_STORE(v[15],out);}
void GXSetTevAlphaOp(GXTevStageID s,GXTevOp op,GXTevBias bias,GXTevScale scale,GXBool clamp,GXTevRegID out){u32*v=tev_configuration[s&15];MATERIAL_STORE(v[16],op);MATERIAL_STORE(v[17],bias);MATERIAL_STORE(v[18],scale);MATERIAL_STORE(v[19],clamp);MATERIAL_STORE(v[20],out);}
void GXSetTevSwapMode(GXTevStageID s,GXTevSwapSel ras,GXTevSwapSel tex){MATERIAL_STORE(tev_configuration[s&15][21],ras);MATERIAL_STORE(tev_configuration[s&15][22],tex);}
void GXSetTevKColorSel(GXTevStageID s,GXTevKColorSel sel){MATERIAL_STORE(tev_configuration[s&15][23],sel);}
void GXSetTevKAlphaSel(GXTevStageID s,GXTevKAlphaSel sel){MATERIAL_STORE(tev_configuration[s&15][24],sel);}
void GXSetTevOp(GXTevStageID s,GXTevMode mode){GXTevColorArg c=s?GX_CC_CPREV:GX_CC_RASC;GXTevAlphaArg a=s?GX_CA_APREV:GX_CA_RASA;switch(mode){case GX_MODULATE:GXSetTevColorIn(s,GX_CC_ZERO,GX_CC_TEXC,c,GX_CC_ZERO);GXSetTevAlphaIn(s,GX_CA_ZERO,GX_CA_TEXA,a,GX_CA_ZERO);break;case GX_DECAL:GXSetTevColorIn(s,c,GX_CC_TEXC,GX_CC_TEXA,GX_CC_ZERO);GXSetTevAlphaIn(s,GX_CA_ZERO,GX_CA_ZERO,GX_CA_ZERO,a);break;case GX_BLEND:GXSetTevColorIn(s,c,GX_CC_ONE,GX_CC_TEXC,GX_CC_ZERO);GXSetTevAlphaIn(s,GX_CA_ZERO,GX_CA_TEXA,a,GX_CA_ZERO);break;case GX_REPLACE:GXSetTevColorIn(s,GX_CC_ZERO,GX_CC_ZERO,GX_CC_ZERO,GX_CC_TEXC);GXSetTevAlphaIn(s,GX_CA_ZERO,GX_CA_ZERO,GX_CA_ZERO,GX_CA_TEXA);break;case GX_PASSCLR:GXSetTevColorIn(s,GX_CC_ZERO,GX_CC_ZERO,GX_CC_ZERO,c);GXSetTevAlphaIn(s,GX_CA_ZERO,GX_CA_ZERO,GX_CA_ZERO,a);break;}GXSetTevColorOp(s,GX_TEV_ADD,GX_TB_ZERO,GX_CS_SCALE_1,1,GX_TEVPREV);GXSetTevAlphaOp(s,GX_TEV_ADD,GX_TB_ZERO,GX_CS_SCALE_1,1,GX_TEVPREV);}
void GXSetTevColor(GXTevRegID id,GXColor c){if(memcmp(&tev_color[id&3],&c,sizeof(c))){tev_color[id&3]=c;++material_serial;++color_serial;}}
void GXSetTevKColor(GXTevKColorID id,GXColor c){if(memcmp(&konst_color[id&3],&c,sizeof(c))){konst_color[id&3]=c;++material_serial;++color_serial;}}
void GXSetColorUpdate(GXBool x){color_update=x;}void GXSetAlphaUpdate(GXBool x){alpha_update=x;}
void GXSetDstAlpha(GXBool en,u8 a){dst_alpha=(en<<8)|a;}void GXSetDither(GXBool x){dither=x;}
void GXSetZCompLoc(GXBool x){zcomp_location=x;}
void GXSetAlphaCompare(GXCompare a,u8 refa,GXAlphaOp op,GXCompare b,u8 refb){alpha_configuration[0]=a;alpha_configuration[1]=refa;alpha_configuration[2]=op;alpha_configuration[3]=b;alpha_configuration[4]=refb;draw.alpha_ref=a|(refa<<3)|(op<<11)|(b<<13)|(refb<<16);}
void GXPixModeSync(void){flush();}
void GXInitTexObj(GXTexObj*o,void*p,u16 w,u16 h,GXTexFmt fmt,GXTexWrapMode ws,GXTexWrapMode wt,u8 mip){memset(o,0,sizeof(*o));o->dummy[0]=(u32)p;o->dummy[1]=(w<<16)|h;o->dummy[2]=fmt;o->dummy[3]=(ws<<16)|(wt<<8)|mip;}
void GXInitTexObjCI(GXTexObj*o,void*p,u16 w,u16 h,GXTexFmt fmt,GXTexWrapMode ws,GXTexWrapMode wt,u8 mip,u32 tlut){GXInitTexObj(o,p,w,h,fmt,ws,wt,mip);o->dummy[4]=tlut;}
void GXInitTexObjLOD(GXTexObj*o,GXTexFilter min,GXTexFilter mag,f32 lo,f32 hi,f32 bias,GXBool clamp,GXBool edge,GXAnisotropy aniso){o->dummy[5]=(min<<16)|mag;memcpy(&o->dummy[6],&lo,4);memcpy(&o->dummy[7],&hi,4);(void)bias;(void)clamp;(void)edge;(void)aniso;}
void GXLoadTexObj(GXTexObj*o,GXTexMapID id){if(id<8&&memcmp(&textures[id],o,sizeof(*o))){textures[id]=*o;++material_serial;}}
void GXInitTlutObj(GXTlutObj*o,void*p,GXTlutFmt fmt,u16 n){o->dummy[0]=(u32)p;o->dummy[1]=fmt;o->dummy[2]=n;}
void GXLoadTlut(GXTlutObj*o,u32 id){if(memcmp(&palettes[id&31],o,sizeof(*o))){palettes[id&31]=*o;++material_serial;}}
void GXInitLightColor(GXLightObj*o,GXColor c){memcpy(&o->dummy[3],&c,4);}
void GXInitLightDir(GXLightObj*o,float x,float y,float z){float*v=(float*)&o->dummy[13];v[0]=-x;v[1]=-y;v[2]=-z;}
void GXInitLightAttn(GXLightObj*o,float a,float b,float c,float d,float e,float f){float*v=(float*)&o->dummy[4];v[0]=a;v[1]=b;v[2]=c;v[3]=d;v[4]=e;v[5]=f;}
void GXLoadLightObjImm(GXLightObj*o,GXLightID id){for(unsigned n=0;n<8;++n)if(id&(1u<<n))lights[n]=*o;}
void GXInitLightPos(GXLightObj*o,float x,float y,float z){float*v=(float*)&o->dummy[10];v[0]=x;v[1]=y;v[2]=z;}
void GXInitLightDistAttn(GXLightObj*o,float distance,float brightness,GXDistAttnFn kind){float*v=(float*)&o->dummy[7];v[0]=1;v[1]=v[2]=0;if(distance<=0||brightness<=0||brightness>=1)return;float k=(1-brightness)/brightness;if(kind==GX_DA_GENTLE)v[1]=k/distance;else if(kind==GX_DA_MEDIUM){v[1]=k/(2*distance);v[2]=k/(2*distance*distance);}else if(kind==GX_DA_STEEP)v[2]=k/(distance*distance);}
void GXInitLightSpot(GXLightObj*o,float cutoff,GXSpotFn kind){float*v=(float*)&o->dummy[4];float c=cosf(cutoff*3.1415927f/180.f),d=(1-c)*(1-c);v[0]=1;v[1]=v[2]=0;if(cutoff<=0||cutoff>90)return;switch(kind){case GX_SP_FLAT:v[0]=-1000*c;v[1]=1000;break;case GX_SP_COS:v[0]=-c/(1-c);v[1]=1/(1-c);break;case GX_SP_COS2:v[0]=0;v[1]=-c/(1-c);v[2]=1/(1-c);break;case GX_SP_SHARP:v[0]=c*(c-2)/d;v[1]=2/d;v[2]=-1/d;break;case GX_SP_RING1:v[0]=-4*c/d;v[1]=4*(1+c)/d;v[2]=-4/d;break;case GX_SP_RING2:v[0]=1-2*c*c/d;v[1]=4*c/d;v[2]=-2/d;break;default:break;}}
