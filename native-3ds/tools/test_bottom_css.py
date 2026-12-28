"""The character select's bottom-screen cards, from the engine's own doors."""
import subprocess
from build import ROOT, UPSTREAM, local_clang
from engine_overlays import adapt
source=adapt(UPSTREAM/'src/melee/mn/mncharsel.c').read_text(encoding='utf-8')
start=source.index('unsigned mp_bottom_css(');end=source.index('\n}\n',start)+2
generated=ROOT/'build/generated';generated.mkdir(parents=True,exist_ok=True)
(generated/'bottom_css_function.inc').write_text(source[start:end])
binary=ROOT/'build/bottom-css-tests.exe'
subprocess.run([local_clang(),'-O2','-Wall','-Werror','-I'+str(generated),str(ROOT/'tests/bottom_css_tests.c'),'-o',str(binary)],check=True)
subprocess.run([str(binary)],check=True)
