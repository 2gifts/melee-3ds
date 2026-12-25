"""Memory card files on the SD card: creating, saving, deleting, renaming and
restoring them, and the Slippi beta's first copy of the unlocked build's,
independently of Melee and the 3DS."""
import subprocess,tempfile
from build import ROOT,local_clang
for test in 'card','card_seed':
    exe=ROOT/('build/'+test.replace('_','-')+'-tests.exe')
    exe.parent.mkdir(exist_ok=True)
    subprocess.run([local_clang(),'-O2','-Wall','-Wextra','-Werror','-Wno-cast-function-type',
        '-Wno-unknown-warning-option','-Wno-stringop-truncation', # fixed-width card names
        '-I'+str(ROOT/'tests/card_sdk'),
        str(ROOT/('tests/'+test+'_tests.c')),'-o',str(exe)],check=True)
    with tempfile.TemporaryDirectory() as folder: # holds the test's own "sdmc:"
        subprocess.run([str(exe)],check=True,cwd=folder)
