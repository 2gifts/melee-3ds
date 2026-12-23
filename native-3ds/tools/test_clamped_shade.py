"""Compare the candidate against the actual scalar TEV evaluator and captures."""
import hashlib,json,subprocess
from build import ROOT,local_clang
from material_fixtures import materials,fixture_source

out=ROOT/'build/clamped-shade-host';out.mkdir(parents=True,exist_ok=True)
source=(ROOT/'port/engine/gx.c').read_text()
reference=source[source.index('static float konst('):source.index('static void raster_color(float*')]
reference+=source[source.index('static float color_arg('):source.index('static void triangle(')]
reference+=source[source.index('static void shade_constant_mask('):source.index('static void canonical_shade_key(')]
(out/'clamped-reference.inc').write_text(reference)
found,material_source=materials()
(out/'clamped-fixtures.inc').write_text(fixture_source(found))
exe=out/'test.exe'
subprocess.run([local_clang(),'-O2','-ffp-contract=off','-I'+str(out),str(ROOT/'tests/clamped_shade_tests.c'),'-lm','-o',str(exe)],check=True)
result=subprocess.run([str(exe)],capture_output=True,text=True)
(out/'result.txt').write_text(result.stdout+result.stderr)
print(result.stdout+result.stderr,end='');result.check_returncode()
(out/'evidence.json').write_text(json.dumps(dict(passed=True,
    material_source=material_source,header_sha256=hashlib.sha256((ROOT/'port/engine/clamped_shade.h').read_bytes()).hexdigest(),
    evaluator_and_cache_source_sha256=hashlib.sha256((ROOT/'port/engine/gx.c').read_bytes()).hexdigest(),
    scope='Differential CPU algebra checks; GPU precision and physical performance unverified'),indent=2)+'\n')
