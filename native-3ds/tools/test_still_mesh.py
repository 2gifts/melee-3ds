"""Models that stand still in a pause: their light, highlights and packed numbers, on the host."""
import subprocess
from build import ROOT,local_clang
exe=ROOT/'build/still-mesh-tests.exe'
exe.parent.mkdir(exist_ok=True)
subprocess.run([local_clang(),'-O2','-Wall','-Wextra','-Werror',str(ROOT/'tests/still_mesh_tests.c'),'-o',str(exe),'-lm'],check=True)
subprocess.run([str(exe)],check=True)
