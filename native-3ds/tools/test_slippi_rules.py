"""Which of Slippi's gameplay codes run online, in replays, over local wireless and offline."""
import subprocess
from build import ROOT,local_clang
exe=ROOT/'build/slippi-rules-tests.exe'
exe.parent.mkdir(exist_ok=True)
subprocess.run([local_clang(),'-std=gnu11','-O1','-Wall','-Wextra','-Werror','-I'+str(ROOT/'port/include'),
    str(ROOT/'tests/slippi_rules_tests.c'),str(ROOT/'port/engine/slippi/rules_by_mode.c'),'-o',str(exe)],check=True)
subprocess.run([str(exe)],check=True)
