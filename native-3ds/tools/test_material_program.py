"""Verify structural cache dependencies against the actual color evaluators."""
import subprocess
from build import ROOT,local_clang
from material_fixtures import materials,fixture_source
out=ROOT/'build/material-program-host';out.mkdir(parents=True,exist_ok=True)
source=(ROOT/'port/engine/gx.c').read_text()
reference=source[source.index('static float konst('):source.index('static void raster_color(float*')]
reference+=source[source.index('static float color_arg('):source.index('static void triangle(')]
(out/'material-reference.inc').write_text(reference)
found,material_source=materials()
(out/'material-fixtures.inc').write_text(fixture_source(found))
exe=out/'test.exe'
subprocess.run([local_clang(),'-O2','-ffp-contract=off','-I'+str(out),str(ROOT/'tests/material_program_tests.c'),'-lm','-o',str(exe)],check=True)
r=subprocess.run([str(exe)],capture_output=True,text=True)
(out/'result.txt').write_text(r.stdout+r.stderr);print(r.stdout+r.stderr,end='');r.check_returncode()
