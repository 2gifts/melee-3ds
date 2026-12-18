"""Pause-screen pictures: when they are taken, the SHOOT legend, MPO files
and framebuffer reads, independently of the engine and the 3DS."""
import subprocess
from build import ROOT,local_clang
exe=ROOT/'build/pause-shot-tests.exe'
exe.parent.mkdir(exist_ok=True)
subprocess.run([local_clang(),'-O2','-Wall','-Wextra','-Werror',str(ROOT/'tests/pause_shot_tests.c'),'-o',str(exe)],check=True)
subprocess.run([str(exe)],check=True)
