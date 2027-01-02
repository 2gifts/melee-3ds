"""Compare the mixer's block decoder (voice_block in port/engine/audio.c) with the per-sample path it replaces."""
import subprocess
from build import ROOT,local_clang
out=ROOT/'build/audio-decoder-test';out.mkdir(parents=True,exist_ok=True)
s=(ROOT/'port/engine/audio.c').read_text()
header=(ROOT/'upstream/melee/extern/dolphin/include/dolphin/ax.h').read_text()
types=header[header.index('typedef struct _AXPBMIX'):header.index('typedef struct _AXVPB')]
decoders=s[s.index('static s16 sample(void*context)'):s.index('/* Development check:')]
pre='''#include <assert.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "audio_math.h"
typedef uint8_t u8;typedef int8_t s8;typedef uint16_t u16;typedef int16_t s16;typedef uint32_t u32;typedef int32_t s32;
static u8 memory[16*1024*1024];static int available=1;
const u8*mp_aram_data(u32 a,unsigned n){return available&&a<=sizeof(memory)-n?memory+a:NULL;}
const u8*mp_aram_base(void){return available?memory:NULL;}
#define mp_platform_panic(text) abort()
'''
test=r'''
static u32 seed=17;static u32 random32(void){seed=seed*1664525+1013904223;return seed;}
static void address(u16*hi,u16*lo,u32 x){*hi=x>>16;*lo=x;}
int main(void){
    for(unsigned i=0;i<sizeof(memory);++i)memory[i]=random32()>>24;
    unsigned formats[]={0,0xA,0x19},rates[]={0,1,32768,65535,65536,65537,131072,262144,524288};
    for(unsigned test=0;test<100000;++test){
        AXPB a;u8*bytes=(u8*)&a;for(unsigned i=0;i<sizeof(a);++i)bytes[i]=random32()>>24;
        a.state=test%13!=0;a.addr.format=formats[test%3];a.addr.loopFlag=test%2;
        u32 current=8+(random32()%8192),end=current+random32()%128,loop=current-4;
        if(test%11==0){current=0xffffffffu-(test%40);end=0xffffffffu;}
        if(test%17==0){current=sizeof(memory)-(test%40);end=current+4;}
        if(test%23==0){current=0;end=test%4;loop=0;}
        address(&a.addr.currentAddressHi,&a.addr.currentAddressLo,current);address(&a.addr.endAddressHi,&a.addr.endAddressLo,end);address(&a.addr.loopAddressHi,&a.addr.loopAddressLo,loop);
        available=test%31!=0;u32 phaseA=random32()%65536,phaseB=phaseA,ratio=rates[test%9];
        a.srcSelect=test%5==0?2:test%2;a.src.ratioHi=ratio>>16;a.src.ratioLo=ratio;
        for(unsigned j=0;j<4;++j)a.src.last_samples[j]=random32();
        AXPB b=a;
        for(unsigned block=0;block<3;++block){
            s16 history[4],expected[96],actual[96];
            for(unsigned j=0;j<4;++j)history[j]=a.src.last_samples[j];
            mp_src_block(expected,96,ratio,&phaseA,history,a.srcSelect==2,sample,&a);
            for(unsigned j=0;j<4;++j)a.src.last_samples[j]=history[j];
            voice_block(&b,&phaseB,actual);
            assert(!memcmp(expected,actual,sizeof(actual))&&!memcmp(&a,&b,sizeof(a))&&phaseA==phaseB);
        }
    }
    printf("300000 AX blocks: decoded PCM, complete AXPB state and interpolation phase/history are bit-identical\n");
}
'''
source=out/'test.c';source.write_text(pre+types+decoders+test)
exe=out/'audio-decoder-tests.exe'
subprocess.run([local_clang(),'-O2','-fwrapv','-Wall','-Wextra','-I'+str(ROOT/'port/engine'),str(source),'-o',str(exe)],check=True)
subprocess.run([str(exe)],check=True)
