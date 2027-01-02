"""The random seed of each online frame, as Slippi 3.7.0 makes it."""
import subprocess
from build import ROOT,sanitizer_cc
exe=ROOT/'build/slippi-seed-tests.exe'
exe.parent.mkdir(exist_ok=True)
subprocess.run([sanitizer_cc(),'-std=gnu11','-O1','-g','-Wall','-Wextra','-Werror','-fsanitize=undefined',
    '-I'+str(ROOT/'port/include'),str(ROOT/'tests/slippi_seed_tests.c'),
    str(ROOT/'port/engine/slippi/seed.c'),'-o',str(exe)],check=True)
subprocess.run([str(exe)],check=True)
