/* Textures prepared ahead (port/3ds/texture_warm.h) against the renderer's own
 * texture(), both taken from renderer.c by tools/test_texture_warm.py. */
#include <assert.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "../port/3ds/texture_storage.h"
#include "../port/3ds/texture_decode.h"
#include "../port/3ds/texture_repack.h"
#include "../port/3ds/texture_index.h"
#include "../port/3ds/texture_visibility.h"
typedef uint32_t u32;typedef uint8_t u8;typedef uint16_t u16;
/* ---- citro3d stand-ins ---- */
typedef unsigned GPU_TEXCOLOR;
enum {GPU_RGBA8=0,GPU_RGBA5551=2,GPU_RGB565=3,GPU_LA8=5,GPU_L8=7,GPU_LA4=9,GPU_L4=10};
enum {GPU_TEX_2D,GPU_LINEAR,GPU_NEAREST,GPU_CLAMP_TO_EDGE};
typedef struct {uint8_t*data;unsigned size,maxLevel,mag,min,mip,wrap,flushed;} C3D_Tex;
typedef struct {unsigned w,h,maxLevel;GPU_TEXCOLOR format;unsigned type;int vram;} C3D_TexInitParams;
static unsigned live,fail_allocations;
static unsigned C3D_TexCalcTotalSize(unsigned size,unsigned levels){unsigned n=0;for(unsigned i=0;i<=levels;++i)n+=size>>(2*i);return n;}
static int C3D_TexInitWithParams(C3D_Tex*t,void*c,C3D_TexInitParams p){
    (void)c;if(fail_allocations)return 0;
    *t=(C3D_Tex){.size=p.w*p.h*mp_texture_bits(p.format)/8,.maxLevel=p.maxLevel};
    unsigned n=C3D_TexCalcTotalSize(t->size,t->maxLevel);t->data=malloc(n);memset(t->data,0xa5,n);++live;return 1;
}
static void C3D_TexDelete(C3D_Tex*t){free(t->data);t->data=NULL;--live;}
static void*C3D_Tex2DGetImagePtr(C3D_Tex*t,unsigned level,unsigned*size){
    unsigned at=0;for(unsigned i=0;i<level;++i)at+=t->size>>(2*i);if(size)*size=t->size>>(2*level);return t->data+at;}
static void C3D_TexSetFilter(C3D_Tex*t,unsigned a,unsigned b){t->mag=a;t->min=b;}
static void C3D_TexSetFilterMipmap(C3D_Tex*t,unsigned a){t->mip=a;}
static void C3D_TexSetWrap(C3D_Tex*t,unsigned a,unsigned b){t->wrap=a*16+b;}
static void C3D_TexFlush(C3D_Tex*t){t->flushed=1;}
#define C3D_FrameEnd(x) abort() /* A barrier: never from the background path. */
#define C3D_FrameBegin(x) 0
#define MP_AUDIO_TRACE(a,b) (void)(b)
/* ---- renderer.c's own state ---- */
typedef struct {uintptr_t image;u32 w,h,format;uintptr_t palette;u32 palfmt,palcount,wrap_s,wrap_t;} Draw;
typedef struct {uintptr_t image,palette;u32 format,palfmt,palcount;C3D_Tex tex;unsigned w,h,uw,vh,levels,hash,generation,frame,source_bytes;int retired;} Texture;
typedef struct {Texture texture;unsigned copied_frame;} EfbTexture;
#define EFB_SLOTS 1
static EfbTexture efb_textures[EFB_SLOTS];
static int efb_tag_valid(const EfbTexture*e){(void)e;return 0;}
static Texture textures[MP_TEXTURE_SLOTS];static MPTextureIndex texture_index;
static unsigned texture_count,texture_uploads,texture_evictions,texture_bytes,texture_barriers,texture_generation=1,frame_number=1;
static unsigned texture_budget=16*1024*1024,mp_translator_site;
#define TEXTURE_BUDGET texture_budget
#define TEXTURE_SLOT_BUDGET MP_TEXTURE_SLOTS
static struct {int used;} target_storage,*target=&target_storage;
static void flush_dynamic(void){}
static void texture_vram_forget(const Texture*t){(void)t;}
static void texture_vram_promote(Texture*t){(void)t;}
static void mp_native_tex_bind_invalidate(void){}
static unsigned logged;static void mp_native_log(const char*s){++logged;assert(strlen(s)<95);}
static void mp_native_panic(const char*s){fprintf(stderr,"%s\n",s);abort();}
static unsigned read16(const void*p){const uint8_t*b=p;return b[0]*256+b[1];}
#include "texture_warm_renderer.inc"
/* ---- worker: stepped by hand, or a real thread ---- */
static int threaded,quit;static unsigned signals;
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;static pthread_cond_t wake=PTHREAD_COND_INITIALIZER;
static void texture_warm_signal(void){pthread_mutex_lock(&lock);++signals;pthread_cond_signal(&wake);pthread_mutex_unlock(&lock);}
static void*worker(void*unused){
    for(;;){pthread_mutex_lock(&lock);while(!signals&&!quit)pthread_cond_wait(&wake,&lock);signals=0;int stop=quit;pthread_mutex_unlock(&lock);
        if(stop)return unused;texture_warm_work();}
}
static void frame(void){++frame_number;texture_warm_tick();if(!threaded)texture_warm_work();}
static unsigned finish(void){unsigned n=0;while(warm.count||__atomic_load_n(&warm.state,__ATOMIC_ACQUIRE)!=WARM_IDLE){frame();assert(++n<100000);if(threaded)usleep(100);}return n;}
static void empty(void){while(texture_count)texture_remove(texture_count-1);assert(!texture_bytes&&!live);}
static uint32_t rng=0x7761726d;static uint8_t byte(void){rng=rng*1664525+1013904223;return rng>>24;}

#define N 27
static Draw draws[N];static uint8_t*images[N],palette[512];static unsigned sizes[N];
static void make(void){
    /* Every format the terrain uses and more, at its sizes (Fire has
     * 320x320 CMPR), opaque and transparent, wrapped and clamped. */
    static const unsigned formats[]={14,0,1,2,3,4,5,6,8,9,10},dims[][2]={{320,320},{128,192},{64,64},{8,8},{256,64},{20,12},{250,160}};
    for(unsigned i=0;i<sizeof(palette);++i)palette[i]=byte();
    for(unsigned i=0;i<N;++i){
        Draw d={.w=dims[i%7][0],.h=dims[i%7][1],.format=formats[i%11],.wrap_s=i&1,.wrap_t=(i>>1&1)|1u<<13};
        if(d.format>=8&&d.format<=10){d.palette=(uintptr_t)palette;d.palfmt=i%3;d.palcount=d.format==8?16:256;}
        sizes[i]=mp_texture_source_bytes(d.format,d.w,d.h);images[i]=malloc(sizes[i]);
        for(unsigned k=0;k<sizes[i];++k)images[i][k]=byte();
        if(d.format==14&&i%2)for(unsigned k=0;k<sizes[i];k+=8){images[i][k]=0xff;images[i][k+2]=0;} /* opaque */
        d.image=(uintptr_t)images[i];draws[i]=d;
    }
}
static void queue(void){for(unsigned i=0;i<N;++i)texture_warm_add(&draws[i],!i);}
typedef struct {uint8_t*data;Texture t;} Copy;
static Copy expected[N];
static void check(const Texture*t,const Texture*e,const uint8_t*data){
    assert(t->tex.size==e->tex.size&&t->tex.maxLevel==e->tex.maxLevel&&t->hash==e->hash&&t->levels==e->levels&&t->source_bytes==e->source_bytes);
    assert(t->tex.mag==e->tex.mag&&t->tex.min==e->tex.min&&t->tex.mip==e->tex.mip&&t->tex.wrap==e->tex.wrap&&t->tex.flushed&&!t->retired);
    assert(t->uw==e->uw&&t->vh==e->vh);
    assert(!memcmp(t->tex.data,data,C3D_TexCalcTotalSize(t->tex.size,t->tex.maxLevel)));
}
static void renderer_tests(void){
    make();
    unsigned mipped=0;
    for(unsigned i=0;i<N;++i){Texture*t=texture(&draws[i]);unsigned n=texture_total_bytes(&t->tex);
        expected[i]=(Copy){malloc(n),*t};memcpy(expected[i].data,t->tex.data,n);mipped+=t->tex.maxLevel>0;}
    assert(mipped>N/2);unsigned bytes=texture_bytes,chains=mp_texture_mip_chains;empty();
    for(threaded=0;threaded<2;++threaded){
        pthread_t thread;if(threaded)pthread_create(&thread,NULL,worker,NULL);
        queue();queue();assert(warm.count==N);unsigned uploads=texture_uploads,n=finish();
        assert(warm.prepared==N&&texture_count==N&&texture_bytes==bytes&&texture_uploads==uploads+N&&!warm.base&&!warm.work);
        if(!threaded)assert(n<=2*N+2); /* Two frames each: well inside eight seconds. */
        /* The draws find them, with the exact texels and mip levels. */
        ++frame_number;for(unsigned i=0;i<N;++i)check(texture(&draws[i]),&expected[i].t,expected[i].data);
        assert(texture_uploads==uploads+N&&logged);
        /* Queued again: nothing left to do. */
        queue();finish();assert(warm.prepared==N&&texture_uploads==uploads+N);
        if(threaded){pthread_mutex_lock(&lock);quit=1;pthread_cond_signal(&wake);pthread_mutex_unlock(&lock);pthread_join(thread,NULL);}
        empty();
    }
    threaded=0;assert(mp_texture_mip_chains==3*chains);
    /* Drawn at every possible moment of the work: one copy remains. */
    for(unsigned when=0;when<6;++when){
        texture_warm_add(&draws[0],1);for(unsigned i=0;i<when;++i)frame();
        ++frame_number;check(texture(&draws[0]),&expected[0].t,expected[0].data);finish();
        ++frame_number;check(texture(&draws[0]),&expected[0].t,expected[0].data);assert(texture_count==1&&live==1);empty();
    }
    /* The source is overwritten at every possible moment. */
    for(unsigned when=0;when<6;++when){
        texture_warm_add(&draws[0],1);for(unsigned i=0;i<when;++i)frame();
        images[0][5]^=0x5a;
        texture_warm_dirty((unsigned)draws[0].image,64);
        for(unsigned i=0;i<texture_count;++i)textures[i].generation=texture_generation-1; /* mp_native_texture_dirty */
        finish();++frame_number;Texture*t=texture(&draws[0]);assert(t->hash==texture_hash(&draws[0])&&t->hash!=expected[0].t.hash);
        for(unsigned i=texture_count;i--;)if(textures[i].retired)texture_remove(i);
        assert(texture_count==1);empty();images[0][5]^=0x5a;
    }
    /* A full cache: old textures make room, those of this frame never do. */
    texture(&draws[7]);texture(&draws[14]);unsigned full=texture_bytes;texture_budget=full;
    texture_warm_add(&draws[1],1);
    for(unsigned i=0;i<20;++i){++frame_number;texture(&draws[7]);texture(&draws[14]);texture_warm_tick();texture_warm_work();}
    assert(texture_count==2&&!texture_warm_cached(&draws[1])&&!warm.count&&warm.state==WARM_IDLE&&!texture_barriers);
    texture_warm_add(&draws[1],1);finish();assert(texture_warm_cached(&draws[1])&&texture_bytes<=full);
    texture_budget=16*1024*1024;empty();
    /* No linear memory: give up, the draw decodes. */
    fail_allocations=1;queue();finish();fail_allocations=0;assert(!texture_count&&!live&&!warm.count);
    /* What the draws must handle themselves is refused. */
    Draw d=draws[2];d.image=0;texture_warm_add(&d,1);d=draws[2];d.w=1025;texture_warm_add(&d,1);
    d=draws[2];d.format=7;texture_warm_add(&d,1);d=draws[2];d.wrap_t|=2<<8;texture_warm_add(&d,1);assert(!warm.count);
    for(unsigned i=0;i<WARM_QUEUE+9;++i){d=draws[3];d.image+=i;texture_warm_add(&d,!i);}
    assert(warm.count==WARM_QUEUE);texture_warm_drop();finish();empty();
    printf("Texture preparation: %u textures equal the renderer's own, threaded and stepped; overlap, rewrites, full cache and no memory passed\n",N);
}

/* ---- the terrain's texture list (port/engine/stage_textures.c) ---- */
#define JOBJ_PTCL (1<<5)
#define JOBJ_INSTANCE (1<<12)
#define JOBJ_SPLINE (1<<14)
enum {GX_TF_CMPR=14,GX_TF_C4=8,GX_TF_C14X2=10};
typedef struct {void*image_ptr;u16 width,height;unsigned format;u32 mipmap;} HSD_ImageDesc;
typedef struct {void*lut;unsigned fmt;u32 tlut_name;u16 n_entries;} HSD_TlutDesc;
typedef struct HSD_TObjDesc {struct HSD_TObjDesc*next;unsigned wrap_s,wrap_t;HSD_ImageDesc*imagedesc;HSD_TlutDesc*tlutdesc;} HSD_TObjDesc;
typedef struct {HSD_TObjDesc*texdesc;} HSD_MObjDesc;
typedef struct HSD_DObjDesc {struct HSD_DObjDesc*next;HSD_MObjDesc*mobjdesc;} HSD_DObjDesc;
typedef struct HSD_Joint {u32 flags;struct HSD_Joint*child,*next;union{HSD_DObjDesc*dobjdesc;void*ptcl;}u;} HSD_Joint;
typedef struct {HSD_Joint*unk0;} StageModel;typedef struct {StageModel*unk8;} UnkStageDat;typedef struct {UnkStageDat*unk4;} UnkArchiveStruct;
static UnkArchiveStruct*loaded;static UnkArchiveStruct*grDatFiles_801C6330(int model){return model==3?loaded:NULL;}
static u32 requests[16][10];static unsigned request_count;
void mp_gx_texture_warm(const u32 q[10]){memcpy(requests[request_count++],q,40);}
#define MP_STAGE_TEXTURES_TEST
#include "../port/engine/stage_textures.c"
static void engine_tests(void){
    static char a,b,c,lut;
    HSD_ImageDesc cmpr={&a,320,320,14,0},ci={&b,128,256,8,0},own_mips={&c,64,64,14,1},none={NULL,8,8,14,0};HSD_TlutDesc tlut={&lut,2,0,16};
    HSD_TObjDesc t4={NULL,0,0,&ci,NULL},t3={&t4,0,0,&none,NULL},t2={&t3,0,0,&own_mips,NULL},t1={&t2,1,2,&ci,&tlut},t0={NULL,0,1,&cmpr,NULL};
    HSD_MObjDesc m0={&t0},m1={&t1},bare={NULL};HSD_DObjDesc d2={NULL,&bare},d1={&d2,&m1},d0={NULL,&m0},no_material={&d0,NULL};
    HSD_Joint leaf={0,NULL,NULL,{&d1}},instance={JOBJ_INSTANCE,&leaf,NULL,{NULL}},spline={JOBJ_SPLINE,NULL,&instance,{.ptcl=&a}},
        particles={JOBJ_PTCL,NULL,&spline,{.ptcl=&a}},sibling={0,&leaf,&particles,{NULL}},root={0,&sibling,NULL,{&no_material}};
    StageModel models[4]={{0},{0},{0},{&root}};UnkStageDat stage={models};UnkArchiveStruct archive={&stage};
    mp_stage_textures_warm(3);assert(!request_count); /* not loaded */
    loaded=&archive;mp_stage_textures_warm(4);assert(!request_count);
    mp_stage_textures_warm(3);assert(request_count==2);
    const u32 first[10]={(u32)(uintptr_t)&a,320,320,14,0,0,0,0,1|1u<<13,1},second[10]={(u32)(uintptr_t)&b,128,256,8,(u32)(uintptr_t)&lut,2,16,1,2|1u<<13,0};
    assert(!memcmp(requests[0],first,40)&&!memcmp(requests[1],second,40));
    printf("Terrain textures: joints, instances, splines, palettes and mipmapped images passed\n");
}
int main(void){renderer_tests();engine_tests();return 0;}
