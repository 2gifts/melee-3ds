"""Check GameCube compressed textures and component expansion."""
import subprocess
from build import ROOT,local_clang
cc=local_clang()
exe=ROOT/'build/texture-decode-tests.exe';exe.parent.mkdir(exist_ok=True)
subprocess.run([cc,'-O2','-Wall','-Wextra',str(ROOT/'tests/texture_decode_tests.c'),'-o',str(exe)],check=True)
subprocess.run([str(exe)],check=True)
