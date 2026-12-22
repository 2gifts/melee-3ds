"""Build the Slippi network test tools: on Windows with the llvm-mingw clang in
.toolchain (no other dependencies, and no TLS: ws:// only), elsewhere with cc
and the system's mbedTLS 2.28 (Debian and Ubuntu: libmbedtls-dev).

    python tools/slippi/build_tools.py            # -> build/slippi-tools/*.exe

Tools (the fake matchmaking server is tools/slippi/fake_mm.py):
  slippi_fake_peer.exe  Dolphin-like peer (rollback pacing, 60 fps pads, acks)
  slippi_client.exe     the 3DS self-test (slippi_selftest.c) built for the PC

The client library (port/3ds/slippi, including the vendored ENet) is compiled
from the same sources as the 3DS build.
"""
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SLIPPI = ROOT / 'port/3ds/slippi'
OUT = ROOT / 'build/slippi-tools'


def clang():
    if os.name != 'nt':
        return os.environ.get('CC', 'cc')
    found = sorted((ROOT / '.toolchain').glob('llvm-mingw-*/bin/x86_64-w64-mingw32-clang.exe'))
    if not found:
        raise SystemExit('llvm-mingw clang not found under .toolchain')
    return str(found[-1])


def main():
    cc = clang()
    OUT.mkdir(parents=True, exist_ok=True)
    obj_dir = OUT / 'obj'
    obj_dir.mkdir(exist_ok=True)
    flags = ['-std=gnu11', '-O2', '-g', '-Wall', '-Wextra', '-Wno-unused-parameter', '-Wno-sign-compare',
             '-I' + str(SLIPPI), '-I' + str(SLIPPI / 'enet/include')]
    if os.name == 'nt':
        flags += ['-D_WIN32_WINNT=0x0601', '-DSLIPPI_NO_TLS']
    else:   # what ENet's configure script finds
        flags += ['-DHAS_' + h for h in ('SOCKLEN_T', 'FCNTL', 'POLL', 'GETADDRINFO', 'GETNAMEINFO', 'INET_PTON', 'INET_NTOP', 'MSGHDR_FLAGS')]
    # slippi_files.c, slippi_boot_ui.c, slippi_prefetch.c and slippi_ui.c are 3DS only.
    lib = sorted(p for p in SLIPPI.glob('*.c') if p.name not in ('slippi_files.c', 'slippi_boot_ui.c', 'slippi_prefetch.c', 'slippi_ui.c'))
    enet = sorted((SLIPPI / 'enet').glob('*.c'))
    objects = []
    for src in lib + enet:
        obj = obj_dir / (('enet_' if src.parent.name == 'enet' else '') + src.stem + '.o')
        extra = ['-w'] if src.parent.name == 'enet' else []
        subprocess.run([cc, *flags, *extra, '-c', str(src), '-o', str(obj)], check=True)
        objects.append(obj)
    libs = (['-lws2_32', '-lwinmm', '-ladvapi32'] if os.name == 'nt' else
            ['-lmbedtls', '-lmbedx509', '-lmbedcrypto', '-lpthread'])
    for name, src in (('slippi_fake_peer', 'fake_peer.c'), ('slippi_client', 'client.c')):
        exe = OUT / (name + '.exe')
        subprocess.run([cc, *flags, str(ROOT / 'tools/slippi/src' / src), *map(str, objects), *libs, '-o', str(exe)], check=True)
        print('built', exe)


if __name__ == '__main__':
    sys.exit(main())
