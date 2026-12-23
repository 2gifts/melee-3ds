"""Check the alpha mask matcher and its fragment algebra against the character select doors' GX programs."""
import json,subprocess
from build import ROOT,local_clang

source=(ROOT/'port/engine/gx.c').read_text()
reference=source[source.index('static float konst('):source.index('static void raster_color(float*')]
reference+=source[source.index('static float color_arg('):source.index('static void triangle(')]
reference=reference.replace('if(a==8||a==9)return 1;','if(a==8||a==9)return reference_texture[a==8?k:3];')
reference=reference.replace('if(a==4)return 1;','if(a==4)return reference_texture[3];')
reference=reference.replace('u32*s=tev_configuration[i];float value','u32*s=tev_configuration[i];reference_texture=reference_textures[s[1]&7];float value')
gen=ROOT/'build/generated';gen.mkdir(parents=True,exist_ok=True)
(gen/'mask_reference.inc').write_text(reference)
rows=lambda c:'{'+','.join('{'+','.join(map(str,(c+[0]*480)[i*30:(i+1)*30]))+'}' for i in range(16))+'}'
colors=lambda h:'{'+','.join('{'+','.join(str(int(h[(i*4+j)*2:(i*4+j)*2+2],16)) for j in range(4))+'}' for i in range(4))+'}'
load=lambda name:json.loads((ROOT/f'tests/fixtures/{name}.json').read_text())
masks=load('mask-materials');each=lambda f:'{'+','.join(map(f,masks))+'}'
(gen/'mask_programs.inc').write_text(
    'static const unsigned captured[2][16][30]='+each(lambda d:rows(d['tev_configuration']))+';\n'
    'static const GXColor captured_colors[2][4]='+each(lambda d:colors(d['tev_color']))+';\n'
    'static const GXColor captured_konst[2][4]='+each(lambda d:colors(d['konst_color']))+';\n'
    'static const unsigned captured_cursor[16][30]='+rows(load('cursor-material')['tev_configuration'])+';\n'
    'static const unsigned captured_shield[2][16][30]={'+','.join(rows(d['tev_configuration']) for d in load('shield-materials'))+'};\n')
exe=ROOT/'build/mask-material-tests.exe'
subprocess.run([local_clang(),'-O2','-Wall','-I'+str(gen),str(ROOT/'tests/mask_material_tests.c'),'-lm','-o',str(exe)],check=True)
subprocess.run([str(exe)],check=True)
