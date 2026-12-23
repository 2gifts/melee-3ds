"""Exercise CPU setup policy against mocked SDK successes and failures."""
import subprocess
from build import ROOT,local_clang
cc=local_clang()
exe=ROOT/'build/cpu-speed-tests.exe';exe.parent.mkdir(exist_ok=True)
subprocess.run([cc,'-O2','-Wall','-Wextra','-I'+str(ROOT/'tests/cpu_sdk'),str(ROOT/'tests/cpu_speed_tests.c'),'-o',str(exe)],check=True)
subprocess.run([str(exe)],check=True)
