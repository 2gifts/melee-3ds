"""Memory card files on the SD card: creating, saving, deleting, renaming and
restoring them, independently of Melee and the 3DS."""
import subprocess,tempfile
from build import ROOT,local_clang
exe=ROOT/'build/card-tests.exe'
exe.parent.mkdir(exist_ok=True)
subprocess.run([local_clang(),'-O2','-Wall','-Wextra','-Werror','-Wno-cast-function-type',
    '-Wno-unknown-warning-option','-Wno-stringop-truncation', # fixed-width card names
    '-I'+str(ROOT/'tests/card_sdk'),
    str(ROOT/'tests/card_tests.c'),'-o',str(exe)],check=True)
with tempfile.TemporaryDirectory() as folder: # holds the test's own "sdmc:"
    subprocess.run([str(exe)],check=True,cwd=folder)
