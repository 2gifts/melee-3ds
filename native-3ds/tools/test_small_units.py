"""Run the self-contained tests in tests/ that need no generated source."""
import subprocess
from build import ROOT,local_clang

TESTS='''alpha audio_math audio_src blend_state memory name_tag primitive_expand scissor
shade texture_storage timing vertex_decode'''.split()

out=ROOT/'build/small-units';out.mkdir(parents=True,exist_ok=True)
for name in TESTS:
    exe=out/(name+'.exe')
    subprocess.run([local_clang(),'-O2','-Wall','-Wextra','-Wno-misleading-indentation','-Wno-missing-field-initializers',
        str(ROOT/f'tests/{name}_tests.c'),'-lm','-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
