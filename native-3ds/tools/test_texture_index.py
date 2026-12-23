"""Stress the bounded texture lookup index through dense-array mutations."""
import subprocess
from build import ROOT,local_clang
cc=local_clang()
exe=ROOT/'build/texture-index-tests.exe';exe.parent.mkdir(exist_ok=True)
subprocess.run([cc,'-O2','-Wall','-Wextra',str(ROOT/'tests/texture_index_tests.c'),'-o',str(exe)],check=True)
subprocess.run([str(exe)],check=True)
