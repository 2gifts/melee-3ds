"""The random first stage online: only stages this save has unlocked, no repeats."""
import subprocess
from build import ROOT,local_clang
exe=ROOT/'build/slippi-stage-tests.exe'
exe.parent.mkdir(exist_ok=True)
subprocess.run([local_clang(),'-std=gnu11','-O1','-g','-Wall','-Wextra','-Werror','-fsanitize=undefined',
    str(ROOT/'tests/slippi_stage_tests.c'),'-o',str(exe)],check=True)
subprocess.run([str(exe)],check=True)
