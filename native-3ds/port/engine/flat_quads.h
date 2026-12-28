#ifndef MP_FLAT_QUADS_H
#define MP_FLAT_QUADS_H
#include "gpu_vertex.h"
#include "vertex_decode.h"
/* Unlit single-colour quads (particles, sprites, HUD), resolved on the CPU.
 * The same arithmetic as the general vertex path in gx.c, in the same order,
 * with every decision and division that is fixed for a primitive taken out
 * of the vertex loop. The results are bit-identical. */
typedef struct {unsigned offset,mode,type,count,stride;float scale;const unsigned char*array;} MPFlatField;
typedef struct {
    MPFlatField pos,uv;
    unsigned stride,viewport;     /* bytes per vertex; whether a viewport applies */
    float sx,ox,sy,oy,sz,oz;      /* viewport scale and offset */
    const float(*model)[4],(*projection)[4],(*texture)[4]; /* texture may be NULL */
    float color[4];
} MPFlatPlan;
/* GX_INDEX8, the only indexed mode the plan accepts; otherwise direct. */
#define MP_FLAT_INDEX8 2u
static inline void mp_flat_viewport(MPFlatPlan*p,const float viewport[6]){
    p->viewport=viewport[2]>0&&viewport[3]>0;
    if(!p->viewport)return;
    p->sx=viewport[2]/640.f;p->ox=(2*viewport[0]+viewport[2]-640.f)/640.f;
    p->sy=viewport[3]/480.f;p->oy=(480.f-2*viewport[1]-viewport[3])/480.f;
    p->sz=viewport[5]-viewport[4];p->oz=viewport[5]-1.f;
}
static inline void mp_flat_field(float*out,const MPFlatField*f,const unsigned char*vertex){
    const unsigned char*p=vertex+f->offset;
    if(f->mode==MP_FLAT_INDEX8)p=f->array+*p*f->stride;
    mp_vertex_components(out,p,f->type,f->count,f->scale);
}
static void mp_flat_vertices(const MPFlatPlan*p,const unsigned char*bytes,unsigned count,MPGPUVertex*v){
    const float(*m)[4]=p->model,(*q)[4]=p->projection,(*t)[4]=p->texture;
    for(;count;--count,bytes+=p->stride,++v){
        float pos[3]={0},uv[2]={0},eye[3],clip[4];
        mp_flat_field(pos,&p->pos,bytes);mp_flat_field(uv,&p->uv,bytes);
        for(unsigned r=0;r<3;++r)eye[r]=m[r][0]*pos[0]+m[r][1]*pos[1]+m[r][2]*pos[2]+m[r][3];
        for(unsigned r=0;r<4;++r)clip[r]=q[r][0]*eye[0]+q[r][1]*eye[1]+q[r][2]*eye[2]+q[r][3];
        if(p->viewport){
            clip[0]=clip[0]*p->sx+clip[3]*p->ox;
            clip[1]=clip[1]*p->sy+clip[3]*p->oy;
            clip[2]=clip[2]*p->sz+clip[3]*p->oz;
        }
        for(unsigned r=0;r<4;++r)v->pos[r]=clip[r];
        for(unsigned r=0;r<4;++r)v->color[r]=p->color[r];
        if(t)for(unsigned r=0;r<2;++r)v->uv[r]=t[r][0]*uv[0]+t[r][1]*uv[1]+t[r][2]+t[r][3];
        else{v->uv[0]=uv[0];v->uv[1]=uv[1];}
        v->normal[0]=v->normal[1]=v->normal[2]=0;v->normal[3]=-1;
    }
}
#endif
