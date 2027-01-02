"""Slippi's online settings in config.ini: changing one keeps everything else,
whatever the file's size and the SD writer's progress."""
import subprocess,tempfile
from build import ROOT,local_clang
exe=ROOT/'build/slippi-settings-tests.exe'
exe.parent.mkdir(exist_ok=True)
slippi=ROOT/'port/3ds/slippi'
subprocess.run([local_clang(),'-std=gnu11','-O1','-g','-Wall','-Wextra','-Wno-unused-parameter','-Wno-sign-compare',
    '-DHAS_SOCKLEN_T', # ENet's header, as its configure script finds it
    '-I'+str(ROOT/'tests/card_sdk'),'-I'+str(slippi),'-I'+str(slippi/'enet/include'),
    str(ROOT/'tests/slippi_settings_tests.c'),str(ROOT/'port/3ds/name_text.c'),'-o',str(exe)],check=True)
with tempfile.TemporaryDirectory() as folder: # holds the test's own "sdmc:"
    subprocess.run([str(exe)],check=True,cwd=folder)
