"""The lid during online play: ignored in a match; in the menus it
disconnects, then the console sleeps."""
import subprocess
from build import ROOT,local_clang
exe=ROOT/'build/slippi-lid-tests.exe'
exe.parent.mkdir(exist_ok=True)
slippi=ROOT/'port/3ds/slippi'
subprocess.run([local_clang(),'-std=gnu11','-O1','-g','-Wall','-Wextra','-Wno-unused-parameter','-Wno-sign-compare',
    '-DHAS_SOCKLEN_T', # ENet's header, as its configure script finds it
    '-I'+str(ROOT/'tests/sound_sdk'),'-I'+str(slippi),'-I'+str(slippi/'enet/include'),
    str(ROOT/'tests/slippi_lid_tests.c'),str(ROOT/'port/3ds/name_text.c'),'-o',str(exe)],check=True)
subprocess.run([str(exe)],check=True)
