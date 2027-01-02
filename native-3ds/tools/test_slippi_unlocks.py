"""What a Slippi Direct match adds to the save: hidden fighters, stages and trophies."""
import subprocess
from build import ROOT,local_clang
exe=ROOT/'build/slippi-unlocks-tests.exe'
exe.parent.mkdir(exist_ok=True)
subprocess.run([local_clang(),'-std=gnu11','-O1','-Wall','-Wextra','-Werror','-I'+str(ROOT/'port/include'),
    str(ROOT/'tests/slippi_unlocks_tests.c'),str(ROOT/'port/engine/slippi/unlock_rules.c'),'-o',str(exe)],check=True)
subprocess.run([str(exe)],check=True)
