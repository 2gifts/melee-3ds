"""Check selective geometry invalidation against an independent history."""
import subprocess
from build import ROOT,local_clang
cc=local_clang()
exe=ROOT/'build/source-dirty-tests.exe';exe.parent.mkdir(exist_ok=True)
subprocess.run([cc,'-O2','-Wall','-Wextra',str(ROOT/'tests/source_dirty_tests.c'),'-o',str(exe)],check=True)
subprocess.run([str(exe)],check=True)
