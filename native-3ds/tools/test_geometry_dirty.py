"""The history of writes that tells changed geometry from unchanged, against an unlimited one."""
import subprocess
from build import ROOT,sanitizer_cc
exe=ROOT/'build/geometry-dirty-tests.exe'
exe.parent.mkdir(exist_ok=True)
subprocess.run([sanitizer_cc(),'-std=gnu11','-O1','-g','-Wall','-Wextra','-Werror','-fsanitize=undefined',
    str(ROOT/'tests/geometry_dirty_tests.c'),'-o',str(exe)],check=True)
subprocess.run([str(exe)],check=True)
