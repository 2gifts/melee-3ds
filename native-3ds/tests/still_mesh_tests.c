/* Models that stand still (port/engine/still_mesh.h): lit and placed once, they have to look as if drawn anew. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "../port/engine/still_mesh.h"

static float number(float a,float b){return a+(b-a)*(float)(rand()%10001)/10000.f;}
static int near(float a,float b,float e){return fabsf(a-b)<=e;}
static void camera(float m[3][4]){
    float a=number(-3,3),b=number(-1,1),ca=cosf(a),sa=sinf(a),cb=cosf(b),sb=sinf(b);
    float r[3][4]={{ca,0,sa,number(-50,50)},{sa*sb,cb,-ca*sb,number(-50,50)},{-sa*cb,sb,ca*cb,number(-200,-60)}};
    memcpy(m,r,sizeof(r));
}
static MPStillLight seen_light(const MPStillLight*l,const float view[3][4]){
    MPStillLight o=*l;if(l->pos[3]!=0)mp_still_point(o.pos,view,l->pos);else mp_still_direction(o.pos,view,l->pos);
    mp_still_direction(o.dir,view,l->dir);return o;
}
/* Light does not depend on where the camera is, highlights aside. */
static void light_stays(void){
    for(unsigned t=0;t<2000;++t){float view[3][4],back[3][4];camera(view);assert(mp_still_invert(back,view));
        float p[3]={number(-9,9),number(-9,9),number(-9,9)},n[3]={number(-1,1),number(-1,1),number(.1f,1)},q[3],m[3],r[3];
        mp_still_normalize(n);mp_still_point(q,view,p);mp_still_direction(m,view,n);mp_still_point(r,back,q);
        for(unsigned k=0;k<3;++k)assert(near(r[k],p[k],1e-3f));
        MPStillLight l={.pos={number(-90,90),number(-90,90),number(-90,90),(float)(rand()&1)},.dir={0,.6f,.8f},.distance={1,.01f,0},.cosine={.1f,1,0},
            .attenuation=rand()&1?MP_STILL_SPOT:MP_STILL_NO_ATTENUATION,.clamped_diffuse=rand()&1};
        MPStillLight s=seen_light(&l,view);assert(near(mp_still_light(&l,p,n),mp_still_light(&s,q,m),2e-3f));}
    float view[3][4],back[3][4];camera(view);view[0][0]*=1.5f;assert(!mp_still_invert(back,view));
}
/* What is baked and what the shader adds come to the whole colour. */
static void split_adds_up(void){
    for(unsigned t=0;t<2000;++t){MPStillMaterial m;memset(&m,0,sizeof(m));m.lit[0]=m.lit[1]=1;
        for(unsigned k=0;k<4;++k){m.material0[k]=rand()%4?number(0,1):-1;m.material1[k]=number(0,1);m.shade[1][k]=1;m.shade[3][k]=k<3;m.clamp[k]=1;m.scale[k]=1;}
        for(unsigned k=0;k<3;++k){m.ambient[0][k]=number(0,.5f);m.ambient[1][k]=number(0,.2f);}
        m.lights[0]=1;m.light[0][0]=(MPStillLight){.pos={0,1,0,0},.color={.8f,.7f,.6f},.attenuation=MP_STILL_NO_ATTENUATION,.clamped_diffuse=1};
        m.lights[1]=1;m.light[1][0]=(MPStillLight){.pos={0,1,0,0},.color={1,.9f,.5f},.attenuation=MP_STILL_NO_ATTENUATION,.clamped_diffuse=1};
        float p[3]={0},n[3]={number(-1,1),number(-1,1),number(.1f,1)},c[4]={.3f,.6f,.9f,1},whole[4],base[4],gain[4],s[3];mp_still_normalize(n);
        mp_still_shade(whole,&m,p,n,c,0);mp_still_shade(base,&m,p,n,c,1);mp_still_gain(gain,&m);mp_still_channel(s,&m,1,p,n);
        for(unsigned k=0;k<3;++k)assert(near(mp_still_unit(base[k]+gain[k]*mp_still_unit(s[k])),whole[k],1e-5f));
        assert(near(base[3],whole[3],1e-5f));}
    /* Unlit, with a clamped result that is scaled afterwards. */
    MPStillMaterial m;memset(&m,0,sizeof(m));m.post=1;float c[4]={1,1,1,1},z[3]={0,0,1},out[4];
    for(unsigned k=0;k<4;++k){m.material0[k]=-1;m.shade[1][k]=3;m.clamp[k]=1;m.scale[k]=.5f;m.bias[k]=.25f;}
    mp_still_shade(out,&m,z,z,c,0);assert(near(out[0],.75f,1e-6f));
}
static void highlight_follows(void){
    MPStillHighlight sun={.pos={0,0,1,0}};float at[3]={0,0,0},front[3]={0,0,100},side[3]={100,0,0},h[3];
    mp_still_half(h,&sun,at,front);assert(near(h[2],1,1e-6f));
    mp_still_half(h,&sun,at,side);assert(near(h[0],.70710f,1e-4f)&&near(h[2],.70710f,1e-4f));
    MPStillHighlight lamp={.pos={0,0,10,1}};float off[3]={10,0,10};mp_still_half(h,&lamp,off,front);assert(h[0]<0);
}
static void shorts(void){
    float scale,bias;mp_still_range(-3,9,&scale,&bias);
    for(unsigned i=0;i<1000;++i){float x=number(-3,9);short s=mp_still_short((x-bias)/scale);assert(near((float)s*scale+bias,x,.6f*scale));}
    mp_still_range(2,2,&scale,&bias);assert(mp_still_short((2-bias)/scale)==0&&bias==2);
}
int main(void){light_stays();split_adds_up();highlight_follows();shorts();puts("still mesh: ok");return 0;}
