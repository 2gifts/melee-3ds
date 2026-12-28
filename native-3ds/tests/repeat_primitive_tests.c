/* Runs of small unlit primitives take a short path through GXBegin and the
 * vertex loop. Replay random command streams through the real gx.c with the
 * short path on and off: every submitted draw must be identical, bit for bit. */
#include "../port/engine/gx.c"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

unsigned mp_gx_async,mp_gx_list_uncached;u32 mp_profile_audio;
int mp_be_memcmp_block(const void*a,const void*b,size_t n){return __builtin_memcmp(a,b,n);}
void OSReport(char*f,...){(void)f;}
void HSD_Panic(char*file,u32 line,char*text){fprintf(stderr,"%s:%u %s\n",file,(unsigned)line,text);exit(1);}
u32 mp_platform_ticks(void){return 0;}
void*mp_platform_alloc(unsigned n){return malloc(n);}
void mp_platform_free(void*p){free(p);}
void mp_platform_geometry_retire(void){}

typedef struct {DrawState state;unsigned vertices,indices;RenderVertex v[384];u16 i[1152];} Submitted;
#define MAX_DRAWS 4096
static Submitted*log_[2];static unsigned log_count[2],side;
void mp_platform_submit(const RenderVertex*v,unsigned n,const DrawState*d){
    if(log_count[side]==MAX_DRAWS){fprintf(stderr,"too many draws\n");exit(1);}
    Submitted*s=&log_[side][log_count[side]++];memset(s,0,sizeof(*s));
    s->state=*d;s->state.indices=0;s->vertices=n;s->indices=d->index_count;
    for(unsigned k=0;k<n;++k)s->v[k]=v[k];
    for(unsigned k=0;k<d->index_count;++k)s->i[k]=batch_indices[k];
}

static u32 seed;
static unsigned rnd(unsigned n){seed=seed*1664525u+1013904223u;return (seed>>12)%n;}
static float rf(void){return ((int)rnd(20001)-10000)/137.f;}
static unsigned char stream[4096];static unsigned stream_size;
static void put8(unsigned x){stream[stream_size++]=x;}
static void put32(float f){union{float f;u32 u;}v={f};put8(v.u>>24);put8(v.u>>16);put8(v.u>>8);put8(v.u);}
static const u8 corner[16]={0,0,1,0,1,1,0,1,1,0,0,0,0,1,1,1};
static const u8 other_corner[16]={1,1,0,0,1,0,1,1,0,1,0,0,1,1,0,0};
static const u8 images[8];

static GXColor random_color(void){GXColor c={rnd(256),rnd(256),rnd(256),rnd(256)};return c;}
static void random_matrix(Mtx m){for(int r=0;r<3;++r)for(int c=0;c<4;++c)m[r][c]=rf()/20;}
static void set_tev(unsigned kind){
    GXSetNumTexGens(kind==3?0:1);GXSetNumTevStages(kind==2||kind>=4?2:1);
    GXSetTevOrder(0,kind==3?GX_TEXCOORD_NULL:GX_TEXCOORD0,kind==3?GX_TEXMAP_NULL:GX_TEXMAP0,GX_COLOR0A0);
    GXSetTevColorOp(0,GX_TEV_ADD,GX_TB_ZERO,GX_CS_SCALE_1,GX_TRUE,GX_TEVPREV);
    GXSetTevAlphaOp(0,GX_TEV_ADD,GX_TB_ZERO,GX_CS_SCALE_1,GX_TRUE,GX_TEVPREV);
    switch(kind){
    case 0:GXSetTevColorIn(0,GX_CC_C1,GX_CC_C0,GX_CC_TEXC,GX_CC_ZERO);GXSetTevAlphaIn(0,GX_CA_A1,GX_CA_A0,GX_CA_TEXA,GX_CA_ZERO);break;
    case 1:GXSetTevOp(0,GX_MODULATE);break;
    case 2:GXSetTevColorIn(0,GX_CC_C1,GX_CC_C0,GX_CC_TEXC,GX_CC_ZERO);GXSetTevAlphaIn(0,GX_CA_A1,GX_CA_A0,GX_CA_TEXA,GX_CA_ZERO);
        GXSetTevOrder(1,GX_TEXCOORD0,GX_TEXMAP0,GX_COLOR0A0);
        GXSetTevColorOp(1,GX_TEV_ADD,GX_TB_ZERO,GX_CS_SCALE_1,GX_TRUE,GX_TEVPREV);GXSetTevAlphaOp(1,GX_TEV_ADD,GX_TB_ZERO,GX_CS_SCALE_1,GX_TRUE,GX_TEVPREV);
        GXSetTevColorIn(1,GX_CC_CPREV,GX_CC_ZERO,GX_CC_ZERO,GX_CC_ZERO);GXSetTevAlphaIn(1,GX_CA_ZERO,GX_CA_RASA,GX_CA_APREV,GX_CA_ZERO);break;
    /* A material with a post-texture stage (overlay_material.h): towards C2 by
     * A2, alone or along with an alpha of its own. */
    case 4:case 5:GXSetTevColorIn(0,GX_CC_ZERO,GX_CC_TEXC,kind==4?GX_CC_RASC:GX_CC_C0,GX_CC_ZERO);
        GXSetTevAlphaIn(0,GX_CA_ZERO,GX_CA_TEXA,GX_CA_A0,GX_CA_ZERO);
        GXSetTevOrder(1,GX_TEXCOORD_NULL,GX_TEXMAP_NULL,GX_COLOR0A0);
        GXSetTevColorOp(1,GX_TEV_ADD,GX_TB_ZERO,GX_CS_SCALE_1,GX_TRUE,GX_TEVPREV);GXSetTevAlphaOp(1,GX_TEV_ADD,GX_TB_ZERO,GX_CS_SCALE_1,GX_TRUE,GX_TEVPREV);
        GXSetTevColorIn(1,GX_CC_CPREV,GX_CC_C2,GX_CC_A2,GX_CC_ZERO);
        if(kind==4)GXSetTevAlphaIn(1,GX_CA_ZERO,GX_CA_ZERO,GX_CA_ZERO,GX_CA_APREV);
        else GXSetTevAlphaIn(1,GX_CA_ZERO,GX_CA_APREV,GX_CA_A1,GX_CA_ZERO);
        break;
    default:GXSetTevColorIn(0,GX_CC_C0,GX_CC_ZERO,GX_CC_ZERO,GX_CC_ZERO);GXSetTevAlphaIn(0,GX_CA_A0,GX_CA_ZERO,GX_CA_ZERO,GX_CA_ZERO);break;
    }
}
static void set_texture(unsigned i,unsigned map){
    GXTexObj o;GXInitTexObj(&o,(void*)(images+i),64>>(i&1),64,i&2?GX_TF_IA8:GX_TF_I4,GX_CLAMP,i&4?GX_MIRROR:GX_CLAMP,GX_FALSE);
    GXInitTexObjLOD(&o,GX_LINEAR,GX_LINEAR,0,0,0,0,0,GX_ANISO_1);GXLoadTexObj(&o,map);
}
static void texgen(unsigned mtx,unsigned norm,unsigned func,unsigned source){GXSetTexCoordGen2(GX_TEXCOORD0,func,source,mtx,norm,GX_PTIDENTITY);}
static void reset(void){
    flush();GXClearVtxDesc();GXSetNumChans(1);GXSetNumIndStages(0);
    GXSetChanCtrl(GX_COLOR0A0,GX_FALSE,GX_SRC_REG,GX_SRC_REG,0,GX_DF_NONE,GX_AF_NONE);
    GXSetChanCtrl(GX_COLOR1A1,GX_FALSE,GX_SRC_REG,GX_SRC_REG,0,GX_DF_NONE,GX_AF_NONE);
    for(unsigned f=0;f<2;++f){GXSetVtxAttrFmt(f,GX_VA_POS,GX_POS_XYZ,GX_F32,0);GXSetVtxAttrFmt(f,GX_VA_TEX0,GX_TEX_ST,GX_U8,0);GXSetVtxAttrFmt(f,GX_VA_CLR0,GX_CLR_RGBA,GX_RGBA8,0);}
    GXSetArray(GX_VA_TEX0,corner,2);texgen(GX_IDENTITY,0,GX_TG_MTX2x4,GX_TG_TEX0);
    set_tev(0);set_texture(0,0);set_texture(1,1);GXSetCurrentMtx(0);GXSetZTexture(GX_ZT_DISABLE,GX_TF_Z8,0);
    GXSetViewport(0,0,640,480,0,1);GXSetPixelFmt(GX_PF_RGB8_Z24,GX_ZC_LINEAR);GXSetColorUpdate(1);GXSetAlphaUpdate(1);
    GXSetBlendMode(GX_BM_BLEND,GX_BL_SRCALPHA,GX_BL_ONE,0);GXSetCullMode(GX_CULL_BACK);GXSetZMode(1,GX_LEQUAL,0);
    GXSetAlphaCompare(GX_ALWAYS,0,GX_AOP_AND,GX_ALWAYS,0);GXSetPointSize(6,0);GXEnableTexOffsets(0,0,0);
    for(unsigned i=0;i<4;++i){GXColor c={i,2*i,3*i,255};GXSetTevColor(i,c);GXSetTevKColor(i,c);}
    GXColor white={255,255,255,255};GXSetChanMatColor(GX_COLOR0A0,white);GXSetChanAmbColor(GX_COLOR0A0,white);
    mp_gx_texture_mips(0);mp_gx_display_width(320);GXSetScissor(0,0,640,480);
    memset(texture_mtx,0,sizeof(texture_mtx));memset(textures,0,sizeof(textures));memset(palettes,0,sizeof(palettes));set_texture(0,0);set_texture(1,1);
    fifo_size=remaining=0;line_previous=(RenderVertex){0};Mtx m={{1,0,0,0},{0,1,0,0},{0,0,1,0}};for(unsigned i=0;i<4;++i)GXLoadPosMtxImm(m,3*i);
    Mtx44 p={{1.2f,0,.1f,0},{0,1.6f,-.2f,0},{0,0,-.01f,-1},{0,0,-1,0}};GXSetProjection(p,GX_PERSPECTIVE);
    material_cache.valid=0;texture_used_rgb=texture_used_alpha=0;active_texture=active_coord=0;memset(shade_cache,0,sizeof(shade_cache));
}
/* One change of state between primitives; most often none or a colour. */
static void change(void){
    unsigned k=rnd(100);Mtx m;
    if(k<30)return;
    if(k<55){GXSetTevColor(rnd(4),random_color());return;}
    switch(k-55){
    case 0:case 1:case 2:case 3:set_texture(rnd(6),rnd(2));break;
    case 4:set_tev(rnd(6));break;
    case 5:GXSetTevKColor(rnd(4),random_color());break;
    case 6:GXSetChanMatColor(GX_COLOR0A0,random_color());break;
    case 7:GXSetChanAmbColor(GX_COLOR0A0,random_color());break;
    case 8:{GXColorS10 c={rnd(256),rnd(256),rnd(256),rnd(256)};GXSetTevColorS10(rnd(4),c);break;}
    case 9:case 10:random_matrix(m);GXLoadPosMtxImm(m,3*rnd(4));break;
    case 11:GXSetCurrentMtx(3*rnd(4));break;
    case 12:GXSetBlendMode(GX_BM_BLEND,GX_BL_SRCALPHA,rnd(2)?GX_BL_ONE:GX_BL_INVSRCALPHA,0);break;
    case 13:GXSetAlphaCompare(GX_GREATER,rnd(4),GX_AOP_AND,GX_ALWAYS,0);break;
    case 14:GXSetZMode(1,GX_LEQUAL,rnd(2));break;
    case 15:GXSetCullMode(rnd(2)?GX_CULL_BACK:GX_CULL_NONE);break;
    case 16:GXSetArray(GX_VA_TEX0,rnd(2)?corner:other_corner,2);break;
    case 17:texgen(rnd(2)?GX_IDENTITY:GX_TEXMTX0,0,GX_TG_MTX2x4,GX_TG_TEX0);break;
    case 18:random_matrix(m);GXLoadTexMtxImm(m,GX_TEXMTX0,rnd(2)?GX_MTX2x4:GX_MTX3x4);break;
    case 19:texgen(GX_TEXMTX0,rnd(2),rnd(2)?GX_TG_MTX2x4:GX_TG_MTX3x4,rnd(3)?GX_TG_TEX0:GX_TG_POS);break;
    case 20:GXSetViewport(rnd(50),rnd(50),rnd(4)?300+rnd(340):0,480-rnd(100),0,rnd(2)?1:.5f);break;
    case 21:GXSetPixelFmt(rnd(2)?GX_PF_RGBA6_Z24:GX_PF_RGB8_Z24,GX_ZC_LINEAR);break;
    case 22:GXSetColorUpdate(rnd(2));break;
    case 23:GXSetAlphaUpdate(rnd(2));break;
    case 24:GXSetZTexture(rnd(4)?GX_ZT_DISABLE:GX_ZT_REPLACE,GX_TF_Z8,0);break;
    case 25:GXSetPointSize(rnd(20),rnd(3));break;
    case 26:GXEnableTexOffsets(0,rnd(2),rnd(2));break;
    case 27:GXSetScissor(0,0,300+rnd(3),200);break;
    case 28:mp_gx_texture_mips(rnd(2));break;
    case 29:mp_gx_display_width(320+rnd(2)*80);break;
    case 30:GXSetVtxAttrFmt(rnd(2),GX_VA_TEX0,GX_TEX_ST,GX_U8,rnd(3));break;
    case 31:GXSetNumChans(1+rnd(2));break;
    case 32:GXSetTevOrder(0,GX_TEXCOORD0,rnd(2),GX_COLOR0A0);break;
    case 33:{Mtx44 p={{1+rf()/90,0,.1f,0},{0,1.6f,rf()/90,0},{0,0,-.01f,-1},{0,0,-1,0}};GXSetProjection(p,GX_PERSPECTIVE);break;}
    case 34:GXPixModeSync();break;
    case 35:GXSetChanCtrl(GX_COLOR0A0,rnd(3)==0,GX_SRC_REG,rnd(3)?GX_SRC_REG:GX_SRC_VTX,rnd(2),GX_DF_CLAMP,GX_AF_NONE);break;
    default:break;
    }
}
static void primitives(void){
    /* The engine clears and sets the descriptors before every primitive. */
    unsigned layout=rnd(12)?0:1+rnd(3),fmt=rnd(12)?0:1,quads=rnd(10)?1:1+rnd(6);
    GXPrimitive type=rnd(12)?GX_QUADS:rnd(2)?GX_TRIANGLESTRIP:rnd(4)?GX_TRIANGLES:rnd(2)?GX_LINES:GX_POINTS;
    unsigned n=type==GX_TRIANGLES?3*quads:type==GX_LINES?2*quads:4*quads;
    GXClearVtxDesc();GXSetVtxDesc(GX_VA_POS,GX_DIRECT);
    if(layout==2)GXSetVtxDesc(GX_VA_CLR0,GX_DIRECT);
    if(layout!=1)GXSetVtxDesc(GX_VA_TEX0,layout==3?GX_DIRECT:GX_INDEX8);
    if(rnd(30)==0)n=quads=0;
    if(!n)return;
    GXBegin(type,fmt,n);stream_size=0;
    for(unsigned i=0;i<n;++i){
        put32(rf());put32(rf());put32(rf());
        if(layout==2)for(unsigned k=0;k<4;++k)put8(rnd(256));
        if(layout==3){put8(rnd(2));put8(rnd(2));}else if(layout!=1)put8(rnd(8));
    }
    if(rnd(8))mp_gxr_write_bytes(stream,stream_size);
    else for(unsigned at=0;at<stream_size;){unsigned take=1+rnd(40);if(take>stream_size-at)take=stream_size-at;mp_gxr_write_bytes(stream+at,take);at+=take;}
}
int main(void){
    log_[0]=malloc(MAX_DRAWS*sizeof(Submitted));log_[1]=malloc(MAX_DRAWS*sizeof(Submitted));
    unsigned draws=0,primitives_run=0;
    for(unsigned test=0;test<1500;++test){
        for(side=0;side<2;++side){
            mp_gx_repeat_disable=side;log_count[side]=0;seed=test*7919+1;reset();
            /* Some streams are one long run, to fill the batch. */
            unsigned calm=test%5==0;
            if(calm)set_tev(test/5%3?3+test/5%3:0);
            for(unsigned i=0;i<400;++i){if(calm){if(rnd(3)==0)GXSetTevColor(rnd(3),random_color());}else change();primitives();++primitives_run;}
            flush();
        }
        if(log_count[0]!=log_count[1]){fprintf(stderr,"stream %u: %u draws, expected %u\n",test,log_count[0],log_count[1]);return 1;}
        for(unsigned i=0;i<log_count[0];++i){
            const Submitted*a=&log_[0][i],*b=&log_[1][i];if(!memcmp(a,b,sizeof(*a)))continue;
            fprintf(stderr,"stream %u draw %u differs: %u and %u vertices\n",test,i,a->vertices,b->vertices);
            for(unsigned k=0;k<sizeof(*a)/4;++k){u32 x=((const u32*)a)[k],y=((const u32*)b)[k];
                if(x!=y){fprintf(stderr,"  first at word %u (state is %u words, a vertex 14): %08x, expected %08x\n",k,(unsigned)sizeof(DrawState)/4,x,y);break;}}
            return 1;}
        draws+=log_count[0];
    }
    if(mp_gx_repeated_primitives<100000||mp_gx_flat_quads<100000){fprintf(stderr,"short path barely used: %u, %u\n",mp_gx_repeated_primitives,mp_gx_flat_quads);return 1;}
    printf("repeat primitives: %u primitives, %u identical draws; %u repeated, %u quads in the short loop\n",
        primitives_run/2,draws,mp_gx_repeated_primitives,mp_gx_flat_quads);
    return 0;
}
