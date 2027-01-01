"""Slippi matchmaking without a network: its messages, server addresses, STUN answers and WebSocket frames."""
import subprocess
from build import ROOT,sanitizer_cc
exe=ROOT/'build/slippi-mm-tests.exe'
exe.parent.mkdir(exist_ok=True)
slippi=ROOT/'port/3ds/slippi'
subprocess.run([sanitizer_cc(),'-std=gnu11','-O1','-g','-Wall','-Wextra','-Werror','-D_GNU_SOURCE','-fsanitize=undefined',
    '-I'+str(slippi),str(ROOT/'tests/slippi_mm_tests.c'),
    *(str(slippi/f'slippi_{n}.c') for n in ('mm_msg','stun','ws','json')),'-o',str(exe)],check=True)
subprocess.run([str(exe)],check=True)
