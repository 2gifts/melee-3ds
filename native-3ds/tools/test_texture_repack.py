"""Compare the optimized tiler against the renderer's actual original decoder."""
import subprocess
from build import ROOT,local_clang
source=(ROOT/'port/3ds/renderer.c').read_text()
begin=source.index('static u32 rgba(');end=source.index('static unsigned texture_bucket(',begin)
generated=ROOT/'build/generated/texture_reference.inc';generated.parent.mkdir(parents=True,exist_ok=True)
# The renderer's texture addresses are 32-bit; the host's pointers may not be.
reference=source[begin:end];address='texture_input(unsigned address,'
assert reference.count(address)==1
generated.write_text(reference.replace(address,'texture_input(uintptr_t address,'))
exe=ROOT/'build/texture-repack-tests.exe'
subprocess.run([local_clang(),'-O2','-Wall','-Wextra','-Wno-format','-I'+str(generated.parent),
    str(ROOT/'tests/texture_repack_tests.c'),'-o',str(exe)],check=True)
subprocess.run([str(exe)],check=True)
