"""The opponent's desync checksum is read as one pair: never one packet's
frame number with another's value, which the game would call a desync."""
import subprocess
from build import ROOT,local_clang
exe=ROOT/'build/slippi-checksum-tests.exe'
exe.parent.mkdir(exist_ok=True)
slippi=ROOT/'port/3ds/slippi'
subprocess.run([local_clang(),'-std=gnu11','-O2','-g','-w',
    *('-DHAS_'+h for h in ('SOCKLEN_T','FCNTL','POLL','GETADDRINFO','GETNAMEINFO','INET_PTON','INET_NTOP','MSGHDR_FLAGS')),
    '-I'+str(slippi),'-I'+str(slippi/'enet/include'),
    str(ROOT/'tests/slippi_checksum_tests.c'),str(slippi/'slippi_p2p.c'),str(slippi/'slippi_bridge.c'),
    *map(str,sorted((slippi/'enet').glob('*.c'))),'-lpthread','-o',str(exe)],check=True)
subprocess.run([str(exe)],check=True)
