"""Full fighter models in a pause: whose turn it is, when they show, and how much a frame prepares, independently of the engine and the 3DS."""
import subprocess
from build import ROOT,local_clang
for name in ('models','pace'):
    exe=ROOT/f'build/pause-{name}-tests.exe'
    exe.parent.mkdir(exist_ok=True)
    subprocess.run([local_clang(),'-O2','-Wall','-Wextra','-Werror',str(ROOT/f'tests/pause_{name}_tests.c'),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
