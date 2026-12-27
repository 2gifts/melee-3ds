"""Check which TEV programs are treated as a final colour overlay."""
import subprocess
from build import ROOT,local_clang

exe=ROOT/'build/overlay-material-tests.exe';exe.parent.mkdir(exist_ok=True)
subprocess.run([local_clang(),'-O2','-Wall','-Wextra',str(ROOT/'tests/overlay_material_tests.c'),'-o',str(exe)],check=True)
subprocess.run([str(exe)],check=True)
