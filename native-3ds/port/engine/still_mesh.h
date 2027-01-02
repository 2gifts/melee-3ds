#ifndef MP_STILL_MESH_H
#define MP_STILL_MESH_H
#include <math.h>
#include <string.h>
/* A model that stands still, in the world instead of in front of a camera.
 *
 * In a pause nobody moves, only the camera. The vertices of a fighter are
 * moved by their bones once, to where they are in the world, and lit once.
 * What is left for each frame is one camera matrix for the whole fighter, and
 * what depends on the camera: highlights (the specular channel of HSD's
 * materials) and reflections (texture coordinates made from the normal).
 * The formulas are those of tools/generate_vertex_shader.py and of the
 * texture coordinates in gx.c; port/3ds/still.v.pica does the rest.
 * Numbers in the machine's own byte order; tests/still_mesh_tests.c. */
enum { MP_STILL_HIGHLIGHTS=2, MP_STILL_LIGHTS=4 };
/* A light of MPGPUUniforms, in the world. */
typedef struct { float pos[4],dir[3],distance[3],cosine[3],color[3]; int attenuation,unsigned_diffuse,clamped_diffuse; } MPStillLight;
enum { MP_STILL_SPECULAR=0, MP_STILL_SPOT=1, MP_STILL_NO_ATTENUATION=2 };
typedef struct {
    MPStillLight light[2][MP_STILL_LIGHTS];unsigned lights[2],lit[2];
    float ambient[2][3],material0[4],material1[4],shade[5][4],clamp[4],scale[4],bias[4];int post;
} MPStillMaterial;
/* A highlight: its light and where the camera's half vector was (world). */
typedef struct { float pos[4],half[3],distance[3],color[3]; } MPStillHighlight;
typedef struct { float pos[3],uv[2],normal[3]; unsigned char color[4],gates; } MPStillRaw;
/* For the GPU. Without highlights and reflections the normal is left out. */
typedef struct { short pos[4],uv[2]; unsigned char color[4]; short normal[4]; } MPStillVertex;
#define MP_STILL_SHORT_STRIDE 16u

static inline float mp_still_dot(const float*a,const float*b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
static inline void mp_still_normalize(float*v){float n=mp_still_dot(v,v);if(n>1e-12f){n=1.f/sqrtf(n);v[0]*=n;v[1]*=n;v[2]*=n;}}
static inline void mp_still_point(float*out,const float m[3][4],const float*p){
    for(unsigned i=0;i<3;++i)out[i]=m[i][0]*p[0]+m[i][1]*p[1]+m[i][2]*p[2]+m[i][3];}
static inline void mp_still_direction(float*out,const float m[3][4],const float*p){
    for(unsigned i=0;i<3;++i)out[i]=m[i][0]*p[0]+m[i][1]*p[1]+m[i][2]*p[2];}
static inline void mp_still_concat(float out[3][4],const float a[3][4],const float b[3][4]){
    for(unsigned i=0;i<3;++i)for(unsigned j=0;j<4;++j)out[i][j]=a[i][0]*b[0][j]+a[i][1]*b[1][j]+a[i][2]*b[2][j]+(j==3?a[i][3]:0);}
/* World from camera. 0 if the camera matrix does more than turn and move: then light is not the same in both. */
static inline int mp_still_invert(float out[3][4],const float view[3][4]){
    for(unsigned i=0;i<3;++i)for(unsigned j=i;j<3;++j){
        float d=mp_still_dot(view[i],view[j])-(i==j);if(!(d>-.002f&&d<.002f))return 0;}
    for(unsigned i=0;i<3;++i){for(unsigned j=0;j<3;++j)out[i][j]=view[j][i];
        out[i][3]=-(view[0][i]*view[0][3]+view[1][i]*view[1][3]+view[2][i]*view[2][3]);}
    return 1;
}
/* What a light adds at a point, without its colour. n is of unit length. */
static inline float mp_still_light(const MPStillLight*l,const float*p,const float*n){
    float to[3],square,inverse,facing,weight=1;
    for(unsigned i=0;i<3;++i)to[i]=l->pos[i]-p[i]*l->pos[3];
    square=mp_still_dot(to,to);if(square<1e-12f)square=1e-12f;
    inverse=1.f/sqrtf(square);facing=mp_still_dot(n,to)*inverse;
    if(l->attenuation!=MP_STILL_NO_ATTENUATION){
        float c=mp_still_dot(to,l->dir)*inverse,above,below,distance=square*inverse;
        if(c<0)c=0;
        above=l->cosine[0]+c*(l->cosine[1]+c*l->cosine[2]);
        below=l->distance[0]+distance*l->distance[1]+square*l->distance[2];
        weight=above>0&&below>0?above/below:0;
    }
    if(l->clamped_diffuse&&facing<0)facing=0;
    if(l->unsigned_diffuse)facing=1;
    return facing*weight;
}
static inline float mp_still_unit(float x){return x<0?0:x>1?1:x;}
static inline void mp_still_channel(float*out,const MPStillMaterial*m,unsigned ch,const float*p,const float*n){
    memcpy(out,m->ambient[ch],12);
    for(unsigned i=0;i<m->lights[ch];++i){const MPStillLight*l=&m->light[ch][i];
        float w=mp_still_light(l,p,n);for(unsigned k=0;k<3;++k)out[k]+=l->color[k]*w;}
}
/* A vertex's colour. With highlights: all but the second channel's share, to
 * which the shader adds gain x the channel, then scale and bias. */
static inline void mp_still_shade(float out[4],const MPStillMaterial*m,const float*p,const float*n,const float*color,int highlights){
    float a[4],b[4],light[3];
    for(unsigned k=0;k<4;++k){a[k]=m->material0[k]<0?color[k]:m->material0[k];b[k]=m->material1[k];}
    if(m->lit[0]){mp_still_channel(light,m,0,p,n);for(unsigned k=0;k<3;++k)a[k]*=mp_still_unit(light[k]);}
    if(m->lit[1]&&!highlights){mp_still_channel(light,m,1,p,n);for(unsigned k=0;k<3;++k)b[k]*=mp_still_unit(light[k]);}
    for(unsigned k=0;k<4;++k){
        float x=m->shade[0][k]+m->shade[1][k]*a[k]+m->shade[2][k]*a[3]+m->shade[4][k]*b[3];
        if(!highlights||k==3)x+=m->shade[3][k]*b[k];
        if(highlights||m->clamp[k]!=0)x=mp_still_unit(x);
        out[k]=highlights||!m->post?x:x*m->scale[k]+m->bias[k];
    }
}
static inline void mp_still_gain(float out[4],const MPStillMaterial*m){
    for(unsigned k=0;k<3;++k)out[k]=m->shade[3][k]*m->material1[k];
    out[3]=0;
}
/* HSD's half vector for a highlight on something at AT, seen from EYE. */
static inline void mp_still_half(float out[3],const MPStillHighlight*h,const float*at,const float*eye){
    float light[3],sight[3];
    for(unsigned i=0;i<3;++i){light[i]=h->pos[i]-at[i]*h->pos[3];sight[i]=at[i]-eye[i];}
    mp_still_normalize(light);mp_still_normalize(sight);
    for(unsigned i=0;i<3;++i)out[i]=light[i]-sight[i];
    mp_still_normalize(out);
}
static inline short mp_still_short(float x){x=x<0?x-.5f:x+.5f;return(short)(x<-32767?-32767:x>32767?32767:x);}
/* value = short * scale + bias */
static inline void mp_still_range(float low,float high,float*scale,float*bias){
    *bias=(low+high)*.5f;*scale=high>low?(high-low)/65534.f:1.f;}
#endif
