"""Check the vertex-coloured decal matcher and its fragment algebra against Pokemon Stadium's floor's GX program."""
import json,subprocess
from build import ROOT,local_clang

source=(ROOT/'port/engine/gx.c').read_text()
reference=source[source.index('static float konst('):source.index('static void raster_color(float*')]
reference+=source[source.index('static float color_arg('):source.index('static void triangle(')]
reference=reference.replace('if(a==8||a==9)return 1;','if(a==8||a==9)return reference_texture[a==8?k:3];')
reference=reference.replace('if(a==4)return 1;','if(a==4)return reference_texture[3];')
reference=reference.replace('u32*s=tev_configuration[i];float value','u32*s=tev_configuration[i];reference_texture=reference_textures[s[1]&7];float value')
gen=ROOT/'build/generated';gen.mkdir(parents=True,exist_ok=True)
(gen/'decal_reference.inc').write_text(reference)
rows=lambda d:'{'+','.join('{'+','.join(map(str,(d['tev_configuration']+[0]*480)[i*30:(i+1)*30]))+'}' for i in range(16))+'}'
load=lambda name:json.loads((ROOT/f'tests/fixtures/{name}.json').read_text())
(gen/'decal_programs.inc').write_text(
    'static const unsigned captured[16][30]='+rows(load('decal-material'))+';\n'
    'static const unsigned captured_cursor[16][30]='+rows(load('cursor-material'))+';\n'
    'static const unsigned captured_mask[2][16][30]={'+','.join(map(rows,load('mask-materials')))+'};\n'
    'static const unsigned captured_shield[2][16][30]={'+','.join(map(rows,load('shield-materials')))+'};\n')
exe=ROOT/'build/decal-material-tests.exe'
subprocess.run([local_clang(),'-O2','-Wall','-I'+str(gen),str(ROOT/'tests/decal_material_tests.c'),'-lm','-o',str(exe)],check=True)
subprocess.run([str(exe)],check=True)
