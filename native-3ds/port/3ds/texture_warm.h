#ifndef MP_TEXTURE_WARM_H
#define MP_TEXTURE_WARM_H
/* Textures prepared before their first draw.
 *
 * Decoding a texture and averaging its mip chain costs about 0.2 ms per 1000
 * texels on the console. New terrain on Pokemon Stadium has 0.3-0.8 million
 * texels, all first drawn in the same frame, which held that frame for 100 ms
 * and more. The engine knows the textures about eight seconds earlier and
 * queues them here (port/engine/stage_textures.c).
 *
 * A worker of low priority does the decoding while the engine thread sleeps.
 * It only fills memory it is handed: the render thread allocates, evicts and
 * owns the cache, one step per frame, after the frame went to the GPU.
 *
 *   IDLE -> STAGE   render thread picks a texture
 *   STAGE -> STAGED worker decodes it and settles the storage format
 *   STAGED -> STORE render thread allocates the texture
 *   STORE -> READY  worker writes the texels and the mip chain
 *   READY -> IDLE   render thread adds it to the cache
 *
 * A texture drawn before it is ready is decoded by the draw as always.
 * Included by renderer.c; tests/texture_warm_tests.c supplies stand-ins. */
enum {WARM_IDLE,WARM_STAGE,WARM_STAGED,WARM_STORE,WARM_READY};
#define WARM_QUEUE 64
static struct {
    Draw queue[WARM_QUEUE];unsigned count,next;
    /* The texture in work. The worker owns it in STAGE and STORE. */
    unsigned state;Draw d;unsigned w,h,format,staged,generated,hash,generation,stale;
    uint32_t*base,*work;unsigned capacity;C3D_Tex tex;
    unsigned prepared,first_frame;
} warm;
static void texture_warm_signal(void);

/* One step on the worker. No allocation, no cache access. */
static void texture_warm_work(void){
    unsigned state=__atomic_load_n(&warm.state,__ATOMIC_ACQUIRE);const Draw*d=&warm.d;
    if(state!=WARM_STAGE&&state!=WARM_STORE)return;
    unsigned texels=warm.w*warm.h,bytes=mp_texture_source_bytes(d->format,d->w,d->h);
    if(state==WARM_STAGE){
        /* The hash comes first: should the source change meanwhile, the next
         * draw's hash differs and it decodes the texture again. */
        warm.hash=texture_hash(d);warm.format=mp_texture_format(d->format,d->palfmt);warm.staged=0;
        if(warm.format==0&&texture_compact_candidate(d)){
            memset(warm.base,0,texels*4);texture_decode_into(warm.base,warm.w,warm.h,d,0,bytes,texels*4);
            warm.format=texture_compact_format(warm.base,texels);warm.staged=1;
        }
        __atomic_store_n(&warm.state,WARM_STAGED,__ATOMIC_RELEASE);
    }else{
        if(warm.staged)texture_compact_store(warm.tex.data,warm.base,texels,warm.format);
        else{memset(warm.tex.data,0,warm.tex.size);texture_decode_into(warm.tex.data,warm.w,warm.h,d,warm.format,bytes,warm.tex.size);}
        if(warm.generated){
            if(!warm.staged)for(unsigned k=0;k<texels;++k)warm.base[k]=texel_load(warm.tex.data,k,warm.format);
            texture_generate_levels(&warm.tex,warm.base,warm.w,warm.h,warm.generated,warm.format,(d->wrap_s&255)==0,(d->wrap_t&255)==0,warm.work);
        }
        C3D_TexFlush(&warm.tex);
        __atomic_store_n(&warm.state,WARM_READY,__ATOMIC_RELEASE);
    }
}
static int texture_warm_cached(const Draw*d){const Texture*t=texture_lookup(d);return t&&t->generation==texture_generation;}
static int texture_warm_room(unsigned bytes){
    while(texture_count>=TEXTURE_SLOT_BUDGET||texture_bytes+bytes>TEXTURE_BUDGET)if(!texture_evict())return 0;
    return 1;
}
static void texture_warm_give(unsigned state){__atomic_store_n(&warm.state,state,__ATOMIC_RELEASE);texture_warm_signal();}
static void texture_warm_drop(void){warm.count=warm.next=0;}
/* Start on the next texture that still needs it. */
static void texture_warm_next(void){
    while(warm.next<warm.count){
        const Draw*d=&warm.queue[warm.next++];
        if(texture_warm_cached(d)){++warm.prepared;continue;}
        unsigned w=8,h=8;while(w<d->w)w*=2;while(h<d->h)h*=2;
        if(w*h>warm.capacity){
            free(warm.base);free(warm.work);warm.capacity=0;
            warm.base=malloc(w*h*4);warm.work=malloc(MIP_WORK_TEXELS(w,h)*4);
            if(!warm.base||!warm.work){texture_warm_drop();break;}
            warm.capacity=w*h;
        }
        warm.d=*d;warm.w=w;warm.h=h;warm.generated=generated_levels(d,w,h);warm.generation=texture_generation;warm.stale=0;
        texture_warm_give(WARM_STAGE);return;
    }
    if(warm.base||warm.work){free(warm.base);free(warm.work);warm.base=warm.work=NULL;warm.capacity=0;}
    if(warm.count){
        char text[96];snprintf(text,sizeof(text),"Textures prepared ahead: %u of %u in %u frames\n",warm.prepared,warm.count,frame_number-warm.first_frame);
        mp_native_log(text);texture_warm_drop();
    }
}
/* Once a frame on the render thread, after the frame went to the GPU: the
 * textures it drew carry this frame's number and cannot be evicted here. */
static void texture_warm_tick(void){
    unsigned state=__atomic_load_n(&warm.state,__ATOMIC_ACQUIRE);
    if(state==WARM_STAGE||state==WARM_STORE||(state==WARM_IDLE&&!warm.count))return;
    if(state==WARM_STAGED&&!warm.stale){
        unsigned bytes=C3D_TexCalcTotalSize(warm.w*warm.h*mp_texture_bits(warm.format)/8,warm.generated);
        int ok=texture_warm_room(bytes);
        while(ok&&!C3D_TexInitWithParams(&warm.tex,NULL,(C3D_TexInitParams){warm.w,warm.h,warm.generated,(GPU_TEXCOLOR)warm.format,GPU_TEX_2D,false}))ok=texture_evict();
        mp_native_tex_bind_invalidate();
        if(ok){texture_warm_give(WARM_STORE);return;}
        texture_warm_drop(); /* No memory: the draws decode what they need. */
    }else if(state==WARM_READY){
        if(!warm.stale&&!texture_warm_cached(&warm.d)&&texture_warm_room(texture_total_bytes(&warm.tex))){
            Texture*old=texture_lookup(&warm.d);if(old)old->retired=1;
            Texture*t=&textures[texture_count];t->tex=warm.tex;
            texture_register(t,&warm.d,0,warm.hash,mp_texture_source_bytes(warm.d.format,warm.d.w,warm.d.h));
            t->generation=warm.generation;texture_filters(t,&warm.d,0,warm.generated);
            if(warm.generated){++mp_texture_mip_chains;mp_texture_mip_bytes+=texture_total_bytes(&t->tex)-t->tex.size;}
            ++warm.prepared;
        }else C3D_TexDelete(&warm.tex);
        mp_native_tex_bind_invalidate();
    }
    __atomic_store_n(&warm.state,WARM_IDLE,__ATOMIC_RELEASE);
    texture_warm_next();
}
/* The source of the texture in work was written: what is decoded from it is
 * not kept. */
static void texture_warm_dirty(unsigned changed,unsigned bytes){
    if(__atomic_load_n(&warm.state,__ATOMIC_ACQUIRE)!=WARM_IDLE&&mp_texture_source_overlap(warm.d.image,mp_texture_source_bytes(warm.d.format,warm.d.w,warm.d.h),
        warm.d.palette,warm.d.palcount,changed,bytes))warm.stale=1;
}
/* Queue one texture; `first` starts a new list. Textures with a mip chain of
 * their own are left to their first draw. */
static void texture_warm_add(const Draw*d,unsigned first){
    if(first){texture_warm_drop();warm.prepared=0;warm.first_frame=frame_number;}
    if(warm.count>=WARM_QUEUE||!d->image||!d->w||!d->h||d->w>1024||d->h>1024||draw_levels(d))return;
    if(d->format>6&&d->format!=8&&d->format!=9&&d->format!=10&&d->format!=14)return;
    for(unsigned i=0;i<warm.count;++i){const Draw*q=&warm.queue[i];
        if(q->image==d->image&&q->palette==d->palette&&q->format==d->format&&q->palfmt==d->palfmt&&q->palcount==d->palcount&&q->w==d->w&&q->h==d->h)return;}
    warm.queue[warm.count++]=*d;
}
#endif
