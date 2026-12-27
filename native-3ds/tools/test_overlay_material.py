"""Check the post-texture light and blend matchers, and their combiner algebra against gx.c's TEV evaluator."""
import subprocess
from build import ROOT,local_clang

source=(ROOT/'port/engine/gx.c').read_text()
def section(start,end):
    begin=source.index(start);return source[begin:source.index(end,begin)]
reference=section('static float konst(','static void raster_color(float*')+section('static float color_arg(','static void triangle(')
reference=reference.replace('if(a==8||a==9)return 1;','if(a==8||a==9)return texel[a==8?k:3];').replace('if(a==4)return 1;','if(a==4)return texel[3];')
reference+=section('static unsigned shade_stages(','static float dot3(')+section('/* The raster alphas when constant','static void prepare_material_stages(')
gen=ROOT/'build/generated';gen.mkdir(parents=True,exist_ok=True)
(gen/'overlay_reference.inc').write_text(reference)
exe=ROOT/'build/overlay-material-tests.exe'
subprocess.run([local_clang(),'-O2','-Wall','-I'+str(gen),str(ROOT/'tests/overlay_material_tests.c'),'-lm','-o',str(exe)],check=True)
subprocess.run([str(exe)],check=True)
