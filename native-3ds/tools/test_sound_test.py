"""Test Sound Test lid-shut playback against a mocked console."""
import subprocess
from build import ROOT,local_clang
exe=ROOT/'build/sound-test-tests.exe';exe.parent.mkdir(exist_ok=True)
subprocess.run([local_clang(),'-O2','-Wall','-Wextra','-Werror','-I'+str(ROOT/'tests/sound_sdk'),
    str(ROOT/'tests/sound_test_tests.c'),'-o',str(exe)],check=True)
subprocess.run([str(exe)],check=True)
