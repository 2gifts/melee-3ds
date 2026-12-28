"""Build the group play test tools (PC): the same sources as the 3DS build (port/3ds/group, port/3ds/localwireless),
over the loopback link, plus the port's platform layer (port/3ds/slippi/slippi_plat.c).

    python tools/group/build_tools.py            # -> build/group-tools/

Tools:
  group_client      a console with test pads: lobby, doors, Start, stage, matches (group_test.py, group_lobby_test.py)
  lw_lobby_client   the localwireless module alone (tools/localwireless/lw_lobby_test.py)

The rules' own host tests (the lobby, auto handicap, the character select, ...) are tools/test_group.py.

On Windows this uses the llvm-mingw clang in .toolchain; on Linux and macOS the system C compiler ($CC, else cc),
which is what the Docker test runner (docker/emu-test.sh) does.
"""
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
GROUP = ROOT / 'port/3ds/group'
LW = ROOT / 'port/3ds/localwireless'
SLIPPI = ROOT / 'port/3ds/slippi'
OUT = Path(os.environ.get('MELEE_GROUP_TOOLS_DIR') or ROOT / 'build/group-tools')
WINDOWS = sys.platform == 'win32'
EXE = '.exe' if WINDOWS else ''


def clang():
    if not WINDOWS:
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
             '-I' + str(GROUP), '-I' + str(LW), '-I' + str(SLIPPI), '-I' + str(ROOT / 'port/include')]
    flags += ['-D_WIN32_WINNT=0x0601'] if WINDOWS else ['-D_GNU_SOURCE', '-pthread']
    libs = ['-lws2_32', '-lwinmm'] if WINDOWS else ['-pthread', '-lm']

    def compile_all(sources, prefix):
        objects = []
        for src in sources:
            obj = obj_dir / (prefix + src.stem + '.o')
            subprocess.run([cc, *flags, '-c', str(src), '-o', str(obj)], check=True)
            objects.append(obj)
        return objects

    lw = compile_all(sorted(LW.glob('*.c')) + [ROOT / 'port/3ds/name_text.c'], 'lw_')
    # group_top_list.c only makes the top screen's pictures, from the 3DS build's Mii heads and stock icons
    group = compile_all([p for p in sorted(GROUP.glob('*.c')) if p.name != 'group_top_list.c'], 'group_')
    plat = compile_all([SLIPPI / 'slippi_plat.c'], 'plat_')

    def link(name, sources, objects):
        exe = OUT / (name + EXE)
        subprocess.run([cc, *flags, *map(str, sources), *map(str, objects), *libs, '-o', str(exe)], check=True)
        print('built', exe)

    link('group_client', [ROOT / 'tools/group/src/group_client.c'], lw + group + plat)
    link('lw_lobby_client', [ROOT / 'tools/localwireless/lw_lobby_client.c'], lw)


if __name__ == '__main__':
    main()
