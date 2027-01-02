#ifndef MP_STILL_DRAW_H
#define MP_STILL_DRAW_H
/* Models that stand still in a pause, recorded once and then drawn from that
 * record alone (why and how: port/engine/still_mesh.h; when: pause_models.c).
 * Included by renderer.c.
 *
 * While a model is drawn the usual way, or only prepared, native_submit hands
 * its draws to still_take, which notes what goes into them. Once it has all its
 * passes a thread of low priority makes the record (still_bake), in
 * the time that is left over: it takes longer than a frame has. Then one request replays
 * a pass: neither the engine nor the GX translator has to touch the model. A
 * replayed draw goes through native_submit too, for its textures and raster
 * state; only program, vertices and uniforms are other ones. What belongs to
 * the camera rather than to the material comes with the request. */
#include "../engine/still_mesh.h"
enum { STILL_SLOTS=12, STILL_PASSES=3, STILL_LISTS=STILL_SLOTS*STILL_PASSES, STILL_MAX_DRAWS=128,
       STILL_MAX_VERTICES=12288, STILL_MAX_INDICES=36864, STILL_PROGRAM=4, STILL_UNIFORMS=18 };
/* Words of a Draw, and the bits in them that belong to the camera (BE8). */
enum { DRAW_BLEND=10,DRAW_MASK=15,DRAW_WRAP_T=19,DRAW_GPU=20,DRAW_INDICES,DRAW_COUNT,DRAW_GEOMETRY,DRAW_SCISSOR,DRAW_WIDTH=31,DRAW_LAYER=32,DRAW_CONVERGENCE=35 };
_Static_assert(offsetof(Draw,blend)==4*DRAW_BLEND&&offsetof(Draw,color_mask)==4*DRAW_MASK&&offsetof(Draw,wrap_t)==4*DRAW_WRAP_T&&offsetof(Draw,gpu)==4*DRAW_GPU&&
    offsetof(Draw,geometry_id)==4*DRAW_GEOMETRY&&offsetof(Draw,scissor)==4*DRAW_SCISSOR&&offsetof(Draw,screen_width)==4*DRAW_WIDTH&&offsetof(Draw,layer)==4*DRAW_LAYER&&
    offsetof(Draw,convergence)==4*DRAW_CONVERGENCE&&sizeof(Draw)==144,"Draw words");
/* With how a fading model is drawn. */
#define STILL_BLEND __builtin_bswap32(MP_DRAW_RGBA6_Z24|MP_DRAW_LEFT_CAPTURE|MP_DRAW_GHOST|0xff000000u)
#define STILL_MASK __builtin_bswap32(8u) /* alpha, where the picture has any */
#define STILL_WRAP __builtin_bswap32(1u<<13)
/* What the recorded draws of one material share: equal ones become one draw. */
typedef struct {
    u32 draw[36];MPTextureLayer layer; /* BE8 words, as native_submit reads them */
    MPStillHighlight highlight[MP_STILL_HIGHLIGHTS];unsigned highlights;
    float gain[4],ambient[4],scale[4],bias[4];
    unsigned layered,reflection;float reflect[2][4]; /* texture coordinate from a direction in the camera's view */
} StillMaterial;
typedef struct {
    StillMaterial m;
    unsigned vertices,indices,stride;const u8*vertex;const u16*index;
    float uv_scale[2],uv_bias[2],at[3],offset[MP_STILL_HIGHLIGHTS][3];
} StillDraw;
typedef struct { unsigned draws;const StillDraw*draw;float scale[3],bias[3]; } StillList;
/* The record of a model: a list for each pass. */
typedef struct { unsigned serial;StillDraw*draw;u8*buffer;StillList list[STILL_PASSES]; } StillModel;
typedef struct { u32 op,slot,serial;float view[3][4],projection[4][4];u32 draw[36]; } StillRequest; /* gx.c */
static StillModel still_model[STILL_SLOTS];
static u8 still_keep[STILL_SLOTS]; /* its vertices left the cache too early once in this pause: copy them */
static volatile unsigned still_state[STILL_SLOTS]; /* serial*4 + 1 ready, 2 refused, 3 to be taken again */
static struct { void*buffer;unsigned frame; } still_freed[2*STILL_SLOTS];
/* A draw as native_submit had it (its vertices stay in the geometry cache, where
 * they never change, or a copy), and a model on its way to becoming a record.
 * The renderer owns a job that is FREE, TAKEN or DONE, the thread one that is QUEUED. */
typedef struct { u32 draw[36];MPTextureLayer layer;MPGPUUniforms uniforms;unsigned pass,layered,texgen,vertices,indices;float us,vs;const Vertex*vertex;const u16*index; } StillInput;
enum { STILL_FREE, STILL_TAKEN, STILL_QUEUED, STILL_DONE };
typedef struct {
    unsigned phase,dropped; /* atomic */
    unsigned stale; /* the cache let go of some of its vertices: to be taken again */
    unsigned slot,serial,refused,draws,vertices,indices,copied,copied_indices;float world[3][4],eye[3];
    StillInput*input;Vertex*vertex;u16*index; /* one allocation, kept until the pause is over; vertices that are not cached */
    StillModel made;unsigned bytes,counts[6];u64 take_ticks,queued;
} StillJob;
static StillJob still_job[MP_STILL_JOBS],*still_taking;static unsigned still_taking_pass;
static u64 still_take_ticks; /* in this draw */
static unsigned still_taken_ticks; /* in all, as mp_native_ticks counts */
static struct { MPStillRaw*raw;StillDraw*draw;float(*uv)[2];u16*index; } still_scratch; /* of the thread, one pass */
static Thread still_thread;static LightEvent still_event;static unsigned still_stop,still_over;
static DVLB_s*still_dvlb;static shaderProgram_s still_program;
extern const unsigned char mp_still_shader[];extern const unsigned mp_still_shader_size;
static const StillDraw*still_draw; /* being replayed */
static struct { float view[3][4],projection[4][4],eye[3];u32 draw[36]; } still_camera;
volatile unsigned mp_still_refused[8]; /* development: draws left out by reason */
unsigned mp_still_counts[6]; /* development, the last recorded model: draws before, after; vertices, indices; draws with highlights, reflections */
static float still_float(const void*p){union{u32 u;float f;}v={read32(p)};return v.f;}
static void still_floats(float*out,const void*p,unsigned n){for(unsigned i=0;i<n;++i)out[i]=still_float((const u32*)p+i);}

static int still_init(void){
    still_dvlb=DVLB_ParseFile((u32*)mp_still_shader,mp_still_shader_size);if(!still_dvlb)return 0;
    static const char*const names[]={"clip","texture","eye","unit","gain","ambient","scale","bias","half","falloff","tint"};
    static const u8 rows[]={0,4,6,7,8,9,10,11,12,14,16};
    for(unsigned i=0;i<11;++i)if(DVLE_GetUniformRegister(&still_dvlb->DVLE[0],names[i])!=rows[i])return 0;
    if(DVLE_GetUniformRegister(&still_dvlb->DVLE[0],"reflection")!=0x68||DVLE_GetUniformRegister(&still_dvlb->DVLE[0],"second")!=0x6a)return 0;
    shaderProgramInit(&still_program);shaderProgramSetVsh(&still_program,&still_dvlb->DVLE[0]);return 1;
}
/* These registers belong to the other programs' cache as well (uniform_upload.h). */
static void still_uniform(unsigned i,float x,float y,float z,float w){
    const C3D_FVec*v=&C3D_FVUnif[GPU_VERTEX_SHADER][i];
    uniform_valid[i]=0;
    if(v->x==x&&v->y==y&&v->z==z&&v->w==w)return;
    C3D_FVUnifSet(GPU_VERTEX_SHADER,i,x,y,z,w);
}
static int still_active(void){return still_draw!=NULL;}
static shaderProgram_s*still_selected(void){return &still_program;}
static void still_eye_shift(float scale,float convergence){still_uniform(6,scale,-convergence,-MP_STEREO_POPOUT_LIMIT,0);}
static void still_row(unsigned i,const float*v){still_uniform(i,v[0],v[1],v[2],v[3]);}

static void still_release(StillModel*m){
    if(m->buffer){
        /* The GPU may still read it. */
        unsigned k=0;while(k<2*STILL_SLOTS&&still_freed[k].buffer)++k;
        if(k==2*STILL_SLOTS)mp_native_panic("Recorded models are released too fast");
        still_freed[k].buffer=m->buffer;still_freed[k].frame=frame_number;
    }
    free(m->draw);*m=(StillModel){0};
}
static void still_discard(StillJob*j){ /* a record nobody has drawn from */
    if(j->made.buffer)linearFree(j->made.buffer);
    free(j->made.draw);j->made=(StillModel){0};__atomic_store_n(&j->phase,STILL_FREE,__ATOMIC_RELEASE);
}
static void still_frame_begin(void){
    for(unsigned k=0;k<2*STILL_SLOTS;++k)if(still_freed[k].buffer&&frame_number-still_freed[k].frame>3){
        linearFree(still_freed[k].buffer);still_freed[k].buffer=NULL;}
    unsigned busy=0;
    for(unsigned i=0;i<MP_STILL_JOBS;++i){StillJob*j=&still_job[i];
        unsigned phase=__atomic_load_n(&j->phase,__ATOMIC_ACQUIRE);
        if(phase==STILL_DONE){
            if(j->dropped||j->refused||j->stale){if(!j->dropped)still_state[j->slot]=j->serial*4+(j->stale?3:2);still_discard(j);continue;}
            mp_cache_flush(j->made.buffer,j->bytes);
            still_release(&still_model[j->slot]);still_model[j->slot]=j->made;j->made=(StillModel){0};
            memcpy(mp_still_counts,j->counts,sizeof(mp_still_counts));
            still_state[j->slot]=j->serial*4+1;
            char text[160];snprintf(text,sizeof(text),"Pause model %u recorded: %u draws, %u vertices, %u bytes; taken in %.1f ms, ready %.1f ms later\n",
                j->slot,j->draws,j->vertices,j->bytes,(double)j->take_ticks*1000/SYSCLOCK_ARM11,(double)(svcGetSystemTick()-j->queued)*1000/SYSCLOCK_ARM11);mp_native_log(text);
            __atomic_store_n(&j->phase,STILL_FREE,__ATOMIC_RELEASE);
        }else busy|=phase!=STILL_FREE;
    }
    if(still_over&&!busy){ /* the pause is over */
        still_over=0;
        for(unsigned i=0;i<MP_STILL_JOBS;++i){free(still_job[i].input);still_job[i].input=NULL;}
        free(still_scratch.raw);still_scratch.raw=NULL;
    }
}

/* ---- Taking a model down ---- */
static void still_refuse(unsigned why){still_taking->refused=1;++mp_still_refused[why];}
/* VERTICES and draw_indices: already converted. */
static void still_take(const Draw*d,const u32*state,const Vertex*vertices,int cached,unsigned count,unsigned two_uv,unsigned texgen,float us,float vs){
    StillJob*j=still_taking;u64 start=svcGetSystemTick();
    if(j->refused)return;
    if(!d->gpu||d->points||two_uv){still_refuse(0);return;}
    if(j->draws==STILL_MAX_DRAWS||j->vertices+count>STILL_MAX_VERTICES||j->indices+d->index_count>STILL_MAX_INDICES){still_refuse(2);return;}
    StillInput*in=&j->input[j->draws++];
    memcpy(in->draw,state,sizeof(in->draw));memcpy(&in->uniforms,(const void*)d->gpu,sizeof(in->uniforms));
    in->layered=d->layer!=0;if(d->layer)memcpy(&in->layer,(const void*)d->layer,sizeof(in->layer));
    in->pass=still_taking_pass;in->texgen=texgen;in->us=us;in->vs=vs;in->vertices=count;in->indices=d->index_count;
    in->vertex=vertices;in->index=draw_indices;
    if(!cached||still_keep[j->slot]){
        in->vertex=memcpy(j->vertex+j->copied,vertices,count*sizeof(Vertex));in->index=memcpy(j->index+j->copied_indices,draw_indices,d->index_count*2);
        j->copied+=count;j->copied_indices+=d->index_count;}
    j->vertices+=count;j->indices+=d->index_count;
    start=svcGetSystemTick()-start;still_take_ticks+=start;j->take_ticks+=start;still_taken_ticks+=(unsigned)(start*40500/(SYSCLOCK_ARM11/1000));
}
/* These vertices are about to be freed. A job that reads them may go on, as the
 * memory stays readable, but what it makes is not used. */
static void still_forget(const Vertex*vertices){
    for(unsigned i=0;i<MP_STILL_JOBS;++i){StillJob*j=&still_job[i];unsigned phase=__atomic_load_n(&j->phase,__ATOMIC_ACQUIRE);
        if(phase!=STILL_TAKEN&&phase!=STILL_QUEUED)continue;
        for(unsigned k=0;k<j->draws&&!j->stale;++k)if(j->input[k].vertex==vertices)j->stale=still_keep[j->slot]=1;}
}
static int still_memory(StillJob*j){
    if(!j->input){
        u8*p=malloc(STILL_MAX_DRAWS*sizeof(StillInput)+STILL_MAX_VERTICES*sizeof(Vertex)+STILL_MAX_INDICES*2);if(!p)return 0;
        j->input=(void*)p;j->vertex=(void*)(p+STILL_MAX_DRAWS*sizeof(StillInput));j->index=(void*)(j->vertex+STILL_MAX_VERTICES);}
    if(!still_scratch.raw){ /* then no job is queued */
        unsigned raw=STILL_MAX_VERTICES*sizeof(MPStillRaw),draw=STILL_MAX_DRAWS*sizeof(StillDraw),uv=STILL_MAX_VERTICES*8;
        u8*p=malloc(raw+draw+uv+STILL_MAX_INDICES*2);if(!p)return 0;
        still_scratch.draw=(void*)(p+raw);still_scratch.uv=(void*)(p+raw+draw);still_scratch.index=(void*)(p+raw+draw+uv);still_scratch.raw=(void*)p;}
    return 1;
}

/* ---- Making the record, on the thread ---- */
static int still_fail(StillJob*j,unsigned why){j->refused=1;++mp_still_refused[why];return 0;}
static int still_material(MPStillMaterial*m,StillMaterial*s,const MPGPUUniforms*u,const float world[3][4]){
    const float(*v)[4]=u->value;float value[MP_GPU_UNIFORMS-MP_GPU_LIGHT_POS][4];
    memset(m,0,sizeof(*m));
    still_floats(value[0],v[MP_GPU_LIGHT_POS],4*(MP_GPU_UNIFORMS-MP_GPU_LIGHT_POS));
#define STILL_ROW(i) value[(i)-MP_GPU_LIGHT_POS]
    for(unsigned k=0;k<5;++k)memcpy(m->shade[k],STILL_ROW(MP_GPU_SHADE+k),16);
    memcpy(m->material1,STILL_ROW(MP_GPU_MATERIAL1),16);memcpy(m->clamp,STILL_ROW(MP_GPU_CLAMP),16);
    still_floats(m->material0,u->material0,4);
    m->post=read32(&u->post_transform)!=0;for(unsigned k=0;k<4;++k){m->scale[k]=1;m->bias[k]=0;}
    if(m->post){still_floats(m->scale,u->post_scale,4);still_floats(m->bias,u->post_bias,4);}
    if(read32(&u->constant_color)){ /* flat_vertex reads only the first row */
        memset(m->shade[1],0,4*16);m->post=0;return 1;}
    for(unsigned ch=0;ch<2;++ch){m->lit[ch]=STILL_ROW(MP_GPU_CONFIG+ch)[0]!=0;memcpy(m->ambient[ch],STILL_ROW(MP_GPU_AMBIENT+ch),12);}
    for(unsigned i=0;i<4;++i){
        const float*color=STILL_ROW(MP_GPU_LIGHT_COLOR+i);if(color[3]==0)continue;
        unsigned ch=color[3]==2;if(!m->lit[ch])continue;
        const float*config=STILL_ROW(MP_GPU_CONFIG+ch),*pos=STILL_ROW(MP_GPU_LIGHT_POS+i);
        MPStillLight l={.attenuation=(int)config[3],.unsigned_diffuse=config[1]!=0,.clamped_diffuse=config[2]!=0};
        if(pos[3]!=0)mp_still_point(l.pos,world,pos);else mp_still_direction(l.pos,world,pos);
        l.pos[3]=pos[3];mp_still_direction(l.dir,world,STILL_ROW(MP_GPU_LIGHT_DIR+i));
        memcpy(l.distance,STILL_ROW(MP_GPU_ATTENUATION+i),12);memcpy(l.cosine,STILL_ROW(MP_GPU_COS_ATTENUATION+i),12);memcpy(l.color,color,12);
        if(l.attenuation!=MP_STILL_SPECULAR){m->light[ch][m->lights[ch]++]=l;continue;}
        /* HSD's highlights: the square of the cosine over a value that never gets to zero. */
        float end=l.distance[0]+l.distance[1]+l.distance[2];
        if(!ch||!l.unsigned_diffuse||s->highlights==MP_STILL_HIGHLIGHTS||l.cosine[0]!=0||l.cosine[1]!=0||l.cosine[2]!=1||!(l.distance[0]>0&&end>0&&l.distance[2]<=0))return 0;
        MPStillHighlight*h=&s->highlight[s->highlights++];
        memcpy(h->pos,l.pos,16);memcpy(h->half,l.dir,12);memcpy(h->distance,l.distance,12);memcpy(h->color,l.color,12);
    }
#undef STILL_ROW
    return 1;
}
/* The next draw of a pass, VERTICES of its vertices already being there. */
static int still_add(StillJob*j,const StillInput*in,const Vertex*vertices,const u16*index,unsigned*draws,unsigned at,unsigned ib){
    const MPGPUUniforms*u=&in->uniforms;const unsigned count=in->vertices;const float us=in->us,vs=in->vs;
    for(unsigned i=0;i<count;++i)if(vertices[i].n[3]<0)return still_fail(j,1);
    StillMaterial s;memset(&s,0,sizeof(s));MPStillMaterial m;
    memcpy(s.draw,in->draw,sizeof(s.draw));
    /* These are set when it is replayed. */
    s.draw[DRAW_GPU]=s.draw[DRAW_INDICES]=s.draw[DRAW_COUNT]=s.draw[DRAW_GEOMETRY]=s.draw[DRAW_LAYER]=s.draw[DRAW_WIDTH]=s.draw[DRAW_CONVERGENCE]=0;
    memset(s.draw+DRAW_SCISSOR,0,16);
    s.draw[DRAW_BLEND]&=~STILL_BLEND;s.draw[DRAW_MASK]&=~STILL_MASK;s.draw[DRAW_WRAP_T]&=~STILL_WRAP;
    if(in->layered){s.layered=1;s.layer=in->layer;}
    if(!still_material(&m,&s,u,j->world))return still_fail(j,3);
    if(s.highlights){mp_still_gain(s.gain,&m);memcpy(s.ambient,m.ambient[1],12);
        for(unsigned k=0;k<3;++k)if(s.gain[k]<0)return still_fail(j,4);
        memcpy(s.scale,m.scale,16);memcpy(s.bias,m.bias,16);}
    float(*uv)[2]=NULL;unsigned texgen=in->texgen?read32(&u->texgen_mode):0;
    if(texgen){
        if(MP_TEXGEN_SOURCE(texgen)==0){uv=still_scratch.uv;texgen_compute(uv,vertices,count,u,us,vs);}
        else{
            /* A reflection: the normal as the camera sees it, through the second matrix. */
            unsigned needed=MP_TEXGEN_3X4|MP_TEXGEN_NORMALIZE|MP_TEXGEN_POST;float q[3][4];still_floats(q[0],u->texgen_post,12);
            if(MP_TEXGEN_SOURCE(texgen)!=1||(texgen&needed)!=needed||(texgen&64u)||fabsf(q[2][0])+fabsf(q[2][1])+fabsf(q[2][2])>1e-5f)return still_fail(j,5);
            s.reflection=1;
            if(q[2][3]!=0)for(unsigned k=0;k<8;++k)q[0][k]/=q[2][3];
            for(unsigned k=0;k<4;++k){s.reflect[0][k]=q[0][k]*us;s.reflect[1][k]=(k==3)-q[1][k]*vs;}
        }
    }
    StillDraw*draw=*draws?&still_scratch.draw[*draws-1]:NULL;
    if(!draw||memcmp(&draw->m,&s,sizeof(s))){
        draw=&still_scratch.draw[(*draws)++];memset(draw,0,sizeof(*draw));draw->m=s;
    }
    /* Each of the bones' matrices, in the world. */
    float place[10][3][4],turn[10][3][4];unsigned known=0;
    MPStillRaw*raw=still_scratch.raw+at;
    for(unsigned i=0;i<count;++i,++raw){const Vertex*v=&vertices[i];
        unsigned row=(unsigned)v->n[3],bone=row/3;if(bone>9)return still_fail(j,1);
        if(!(known>>bone&1)){float t[3][4];known|=1u<<bone;
            still_floats(t[0],u->value[MP_GPU_POS+3*bone],12);mp_still_concat(place[bone],j->world,t);
            /* Without lighting there is no normal matrix. */
            if(m.lit[0]||m.lit[1]){still_floats(t[0],u->value[MP_GPU_NORMAL+3*bone],12);}
            else if(s.reflection)still_floats(t[0],u->texgen_matrix,12);
            mp_still_concat(turn[bone],j->world,t);}
        mp_still_point(raw->pos,place[bone],v->p);
        mp_still_direction(raw->normal,turn[bone],v->n);mp_still_normalize(raw->normal);
        const float*t=uv?uv[i]:v->t;raw->uv[0]=s.reflection?0:t[0];raw->uv[1]=s.reflection?0:t[1];
        float color[4];mp_still_shade(color,&m,raw->pos,raw->normal,v->c,s.highlights!=0);
        for(unsigned k=0;k<4;++k)raw->color[k]=(u8)(mp_still_unit(color[k])*255.f+.5f);
        raw->gates=0;
        for(unsigned h=0;h<s.highlights;++h){const MPStillHighlight*l=&s.highlight[h];float to=0;
            for(unsigned k=0;k<3;++k)to+=raw->normal[k]*(l->pos[k]-raw->pos[k]*l->pos[3]);
            if(to>=0)raw->gates|=1u<<h;}
        for(unsigned k=0;k<3;++k)draw->at[k]+=raw->pos[k];
    }
    for(unsigned i=0;i<in->indices;++i)still_scratch.index[ib+i]=(u16)(index[i]+draw->vertices);
    draw->vertices+=count;draw->indices+=in->indices;return 1;
}
/* A pass is complete: pack it. Copies of a vertex stay, and triangles keep their
 * order: on the console dropping and sorting them made the GPU no faster. */
static u8*still_pack(StillJob*j,StillList*l,StillDraw*draw,unsigned draws,unsigned vertices,u8*p){
    l->draw=draw;l->draws=draws;if(!draws)return p;
    const MPStillRaw*raw=still_scratch.raw;const u16*index=still_scratch.index;
    float low[3],high[3],inverse[3];memcpy(low,raw->pos,12);memcpy(high,low,12);
    for(unsigned i=0;i<vertices;++i)for(unsigned k=0;k<3;++k){float x=raw[i].pos[k];if(x<low[k])low[k]=x;if(x>high[k])high[k]=x;}
    for(unsigned k=0;k<3;++k){mp_still_range(low[k],high[k],&l->scale[k],&l->bias[k]);inverse[k]=1.f/l->scale[k];}
    for(unsigned i=0;i<draws;++i){StillDraw*d=&draw[i];*d=still_scratch.draw[i];float turn[2];
        d->stride=d->m.highlights||d->m.reflection?sizeof(MPStillVertex):MP_STILL_SHORT_STRIDE;
        for(unsigned k=0;k<2;++k){float a=raw->uv[k],b=a;
            for(unsigned v=1;v<d->vertices;++v){float x=raw[v].uv[k];if(x<a)a=x;if(x>b)b=x;}
            mp_still_range(a,b,&d->uv_scale[k],&d->uv_bias[k]);turn[k]=1.f/d->uv_scale[k];}
        d->vertex=p;
        for(unsigned v=0;v<d->vertices;++v,++raw,p+=d->stride){MPStillVertex*out=(void*)p;
            for(unsigned k=0;k<3;++k)out->pos[k]=mp_still_short((raw->pos[k]-l->bias[k])*inverse[k]);
            out->pos[3]=1;
            for(unsigned k=0;k<2;++k)out->uv[k]=mp_still_short((raw->uv[k]-d->uv_bias[k])*turn[k]);
            memcpy(out->color,raw->color,4);
            if(d->stride==MP_STILL_SHORT_STRIDE)continue;
            for(unsigned k=0;k<3;++k)out->normal[k]=mp_still_short(raw->normal[k]*32767.f);
            out->normal[3]=(short)raw->gates;}
        memcpy(p,index,d->indices*2);d->index=(void*)p;index+=d->indices;p+=(d->indices*2+7)&~7u;
        /* The highlight where it was: HSD has the joint's place, this the middle of the vertices. */
        for(unsigned k=0;k<3;++k)d->at[k]/=(float)d->vertices;
        for(unsigned h=0;h<d->m.highlights;++h){float half[3];mp_still_half(half,&d->m.highlight[h],d->at,j->eye);
            for(unsigned k=0;k<3;++k)d->offset[h][k]=d->m.highlight[h].half[k]-half[k];}
        j->counts[4]+=d->m.highlights!=0;j->counts[5]+=d->m.reflection;
    }
    j->counts[1]+=draws;return p;
}
static void still_bake(StillJob*j){
    u8*p=j->made.buffer;StillDraw*draw=j->made.draw;unsigned at=0;
    memset(j->counts,0,sizeof(j->counts));j->counts[0]=j->draws;j->counts[2]=j->vertices;j->counts[3]=j->indices;
    for(unsigned pass=0;pass<STILL_PASSES;++pass){unsigned draws=0,vertices=0,indices=0;
        for(;at<j->draws&&j->input[at].pass==pass;++at){const StillInput*in=&j->input[at];
            if(__atomic_load_n(&j->dropped,__ATOMIC_RELAXED)||!still_add(j,in,in->vertex,in->index,&draws,vertices,indices))return;
            vertices+=in->vertices;indices+=in->indices;}
        p=still_pack(j,&j->made.list[pass],draw,draws,vertices,p);draw+=draws;
    }
    if(at!=j->draws)still_fail(j,2); /* the passes did not come in order */
    j->bytes=(unsigned)(p-j->made.buffer);
}
/* Below every other thread of the engine's core, as texture_warm_main. */
static void still_main(void*unused){
    (void)unused;
    for(;;){LightEvent_Wait(&still_event);
        for(;;){StillJob*j=NULL;
            if(__atomic_load_n(&still_stop,__ATOMIC_ACQUIRE))return;
            for(unsigned i=0;i<MP_STILL_JOBS;++i)if(__atomic_load_n(&still_job[i].phase,__ATOMIC_ACQUIRE)==STILL_QUEUED&&(!j||still_job[i].serial<j->serial))j=&still_job[i];
            if(!j)break;
            still_bake(j);__atomic_store_n(&j->phase,STILL_DONE,__ATOMIC_RELEASE);}
    }
}
static int still_start(void){
    if(still_thread)return 1;
    s32 priority=0x30;svcGetThreadPriority(&priority,CUR_THREAD_HANDLE);LightEvent_Init(&still_event,RESET_ONESHOT);
    still_thread=threadCreate(still_main,NULL,32768,priority<0x3e?priority+2:0x3f,-2,false);return still_thread!=NULL;
}
static void still_exit(void){
    if(!still_thread)return;
    __atomic_store_n(&still_stop,1,__ATOMIC_RELEASE);LightEvent_Signal(&still_event);
    threadJoin(still_thread,U64_MAX);threadFree(still_thread);still_thread=NULL;
}

/* ---- Drawing ---- */
static void still_bind(void){ /* in place of the other program's vertices and uniforms */
    const StillDraw*d=still_draw;const StillMaterial*m=&d->m;unsigned normal=d->stride>MP_STILL_SHORT_STRIDE;
    int key=8+(int)normal;
    if(layer_attributes!=key){layer_attributes=key;
        C3D_AttrInfo*a=C3D_GetAttrInfo();AttrInfo_Init(a);AttrInfo_AddLoader(a,0,GPU_SHORT,4);AttrInfo_AddLoader(a,1,GPU_SHORT,2);AttrInfo_AddLoader(a,2,GPU_UNSIGNED_BYTE,4);
        if(normal)AttrInfo_AddLoader(a,3,GPU_SHORT,4);}
#ifdef MP_SMOKE_TEST
    /* The GPU freezes if the stride is not the size of what is declared; an emulator draws it all the same. */
    if(d->stride!=(normal?sizeof(MPStillVertex):MP_STILL_SHORT_STRIDE))mp_native_panic("Recorded vertex stride does not match its format");
#endif
    C3D_BufInfo*b=C3D_GetBufInfo();BufInfo_Init(b);BufInfo_Add(b,d->vertex,d->stride,normal?4:3,normal?0x3210:0x210);
    unsigned bools=m->reflection|(m->highlights!=0)<<1|(m->highlights>1)<<2;
    for(unsigned i=0;i<3;++i)if(((C3D_BoolUnifs[GPU_VERTEX_SHADER]^bools)>>i)&1)C3D_BoolUnifSet(GPU_VERTEX_SHADER,0x68+i,bools>>i&1);
    if(m->reflection)for(unsigned k=0;k<2;++k){float r[3];const float*q=m->reflect[k];
        for(unsigned j=0;j<3;++j)r[j]=q[0]*still_camera.view[0][j]+q[1]*still_camera.view[1][j]+q[2]*still_camera.view[2][j];
        still_uniform(4+k,r[0],r[1],r[2],q[3]);}
    else{still_uniform(4,d->uv_scale[0],d->uv_scale[1],0,0);still_uniform(5,d->uv_bias[0],d->uv_bias[1],0,0);}
    if(!m->highlights)return;
    still_row(8,m->gain);still_row(9,m->ambient);still_row(10,m->scale);still_row(11,m->bias);
    for(unsigned h=0;h<m->highlights;++h){const MPStillHighlight*l=&m->highlight[h];float half[3];
        mp_still_half(half,l,d->at,still_camera.eye);for(unsigned k=0;k<3;++k)half[k]+=d->offset[h][k];
        still_uniform(12+h,half[0],half[1],half[2],0);still_uniform(14+h,l->distance[0],l->distance[1],l->distance[2],0);still_uniform(16+h,l->color[0],l->color[1],l->color[2],0);}
}
static void still_set_camera(const StillRequest*r){
    still_floats(still_camera.view[0],r->view,12);still_floats(still_camera.projection[0],r->projection,16);memcpy(still_camera.draw,r->draw,sizeof(r->draw));
}
static void still_replay(const StillList*l){
    static u32 state[36];
    float world[3][4];if(!mp_still_invert(world,still_camera.view))memset(world,0,sizeof(world));
    for(unsigned k=0;k<3;++k)still_camera.eye[k]=world[k][3];
    renderer_begin();
    for(unsigned i=0;i<4;++i){float row[4];const float*p=still_camera.projection[i];
        for(unsigned j=0;j<4;++j)row[j]=p[0]*still_camera.view[0][j]+p[1]*still_camera.view[1][j]+p[2]*still_camera.view[2][j];
        row[3]+=p[3];
        for(unsigned j=0;j<3;++j){row[3]+=row[j]*l->bias[j];row[j]*=l->scale[j];}
        still_row(i,row);}
    still_uniform(6,0,0,0,0);still_uniform(7,1.f/255,1.f/32767,0,0);
    for(unsigned i=0;i<l->draws;++i){const StillDraw*d=&l->draw[i];const u32*c=still_camera.draw;
        memcpy(state,d->m.draw,sizeof(state));
        state[DRAW_BLEND]|=c[DRAW_BLEND]&STILL_BLEND;state[DRAW_MASK]|=c[DRAW_MASK]&STILL_MASK;state[DRAW_WRAP_T]|=c[DRAW_WRAP_T]&STILL_WRAP;
        memcpy(state+DRAW_SCISSOR,c+DRAW_SCISSOR,16);state[DRAW_WIDTH]=c[DRAW_WIDTH];state[DRAW_CONVERGENCE]=c[DRAW_CONVERGENCE];
        if(d->m.layered)state[DRAW_LAYER]=__builtin_bswap32((u32)&d->m.layer);
        state[DRAW_COUNT]=__builtin_bswap32(d->indices);
        still_draw=d;native_submit(NULL,d->vertices,(const Draw*)state);still_draw=NULL;
    }
}
static void still_drop(unsigned slot){ /* what is on its way for this slot */
    for(unsigned i=0;i<MP_STILL_JOBS;++i){StillJob*j=&still_job[i];
        if(j->slot!=slot)continue;
        if(j->phase==STILL_TAKEN)still_discard(j);
        else __atomic_store_n(&j->dropped,1,__ATOMIC_RELAXED);}
}
static void still_begin(unsigned slot,unsigned pass,unsigned serial,const StillRequest*r){
    StillJob*j=NULL;
    for(unsigned i=0;i<MP_STILL_JOBS;++i)if(still_job[i].phase==STILL_TAKEN&&still_job[i].slot==slot&&still_job[i].serial==serial)j=&still_job[i];
    if(!j){
        if(still_state[slot]==serial*4+3)return; /* there was no room for its first pass */
        still_drop(slot);
        for(unsigned i=0;i<MP_STILL_JOBS&&!j;++i)if(__atomic_load_n(&still_job[i].phase,__ATOMIC_ACQUIRE)==STILL_FREE)j=&still_job[i];
        if(!j){still_state[slot]=serial*4+3;++mp_prepare_missed[slot];return;}
        j->slot=slot;j->serial=serial;j->dropped=j->stale=j->refused=j->draws=j->vertices=j->indices=j->copied=j->copied_indices=0;j->take_ticks=0;j->phase=STILL_TAKEN;
        still_over=0;still_taking=j;float view[3][4];still_floats(view[0],r->view,12);
        if(!still_memory(j)||!still_start())still_refuse(6);
        else if(!mp_still_invert(j->world,view))still_refuse(7);
        for(unsigned k=0;k<3;++k)j->eye[k]=j->world[k][3];
    }
    still_taking=j;still_taking_pass=pass;
}
static void still_taken(unsigned slot,unsigned serial){ /* in all the passes it is drawn in */
    for(unsigned i=0;i<MP_STILL_JOBS;++i){StillJob*j=&still_job[i];
        if(j->phase!=STILL_TAKEN||j->slot!=slot||j->serial!=serial)continue;
        if(j->stale){still_state[slot]=serial*4+3;still_discard(j);return;}
        if(!j->refused&&j->draws){
            j->made.serial=serial;
            j->made.buffer=linearAlloc(j->vertices*sizeof(MPStillVertex)+j->indices*2+8*j->draws);
            j->made.draw=malloc(j->draws*sizeof(StillDraw));
            if(!j->made.buffer||!j->made.draw){j->refused=1;++mp_still_refused[6];}}
        if(j->refused||!j->draws){still_state[slot]=serial*4+2;still_discard(j);return;}
        j->queued=svcGetSystemTick();__atomic_store_n(&j->phase,STILL_QUEUED,__ATOMIC_RELEASE);LightEvent_Signal(&still_event);}
}
void mp_native_still(const void*request){
    const StillRequest*r=request;unsigned op=read32(&r->op),list=read32(&r->slot),serial=read32(&r->serial),slot=list/STILL_PASSES,pass=list%STILL_PASSES;
    still_taking=NULL;
    if(op==MP_STILL_CLEAR){
        for(unsigned i=0;i<STILL_SLOTS;++i){still_drop(i);still_release(&still_model[i]);still_state[i]=still_keep[i]=0;}
        still_over=1;return;}
    if(list>=STILL_LISTS)return;
    if(op==MP_STILL_REPLAY){const StillModel*m=&still_model[slot];if(m->draw&&m->serial==serial){still_set_camera(r);still_replay(&m->list[pass]);}}
    else if(op==MP_STILL_RECORD)still_begin(slot,pass,serial,r);
    else if(op==MP_STILL_RECORDED)still_taken(slot,serial);
}
/* Time spent on taking models down, in the GX thread's own time (gx.c). */
unsigned mp_native_still_ticks(void){return still_taken_ticks;}
/* Engine thread: what became of the recording SERIAL of this slot. */
unsigned mp_native_still_state(unsigned slot){return slot<STILL_SLOTS?still_state[slot]:0;}
#endif
