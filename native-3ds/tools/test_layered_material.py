"""Check the captured GX program against the new fragment-combiner algebra."""
import json,subprocess
from build import ROOT,local_clang

source=(ROOT/'port/engine/gx.c').read_text()
reference=source[source.index('static float konst('):source.index('static void raster_color(float*')]
reference+=source[source.index('static float color_arg('):source.index('static void triangle(')]
reference=reference.replace('if(a==8||a==9)return 1;','if(a==8||a==9)return reference_texture[a==8?k:3];')
reference=reference.replace('if(a==4)return 1;','if(a==4)return reference_texture[3];')
reference=reference.replace('u32*s=tev_configuration[i];float value',
    'u32*s=tev_configuration[i];reference_texture=reference_textures[s[1]&7];float value')
capture=ROOT/'build/turnip-live-material.json'
if capture.exists():program=json.loads(capture.read_text())['tev_configuration'] # tools/trace_turnip_material.py
else:
    # No local capture: write out the chain port/engine/layered_material.h documents.
    # Per stage: texcoord, texture, channel, then color and alpha inputs, op, bias, scale, clamp, register.
    program=[]
    for order,rgb,alpha,subtract,register,konst in (
            ((255,255,4),(15,15,15,14),(7,7,7,7),0,0,12),((0,0,4),(0,8,14,15),(7,7,7,0),0,0,16),
            ((1,1,4),(8,15,15,0),(1,4,4,7),1,0,0),((255,255,4),(15,0,10,15),(7,0,5,7),0,0,0)):
        opaque=int(len(program)>=60)
        program+=[*order,*rgb,*alpha,subtract,0,0,1,register,0,0,0,opaque,0,0,0,konst,0,*[0]*5]
    program+=[0]*(480-len(program))
gen=ROOT/'build/generated';gen.mkdir(parents=True,exist_ok=True)
(gen/'layered_reference.inc').write_text(reference)
(gen/'turnip_material.inc').write_text('static const unsigned captured[16][30]={'+
    ','.join('{'+','.join(map(str,program[i*30:(i+1)*30]))+'}' for i in range(16))+'};\n')
exe=ROOT/'build/layered-material-tests.exe'
subprocess.run([local_clang(),'-O2','-Wall','-Wno-unused-variable','-I'+str(gen),str(ROOT/'tests/layered_material_tests.c'),'-lm','-o',str(exe)],check=True)
subprocess.run([str(exe)],check=True)
