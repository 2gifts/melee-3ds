"""Run every tools/test_*.py and tests/test_*.py that needs no emulator, several at once.

    python3 tools/run_host_tests.py [name ...]     # names as in test_NAME.py; default: all
    docker/check.sh host                           # the same in Docker, on a copy of the checkout

Tests that read a finished release build run when there is one (build/game-release, dist/) and are listed as skipped
otherwise, as are those that need files only their author has. Each test's output: build/host-tests/<name>.log.
"""
import os
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build/host-tests'
CIA = 'dist/home-menu/melee-3ds.cia'
ELF = 'build/game-release/melee-linked.elf'
# name: the file it needs, and its arguments
NEEDS_BUILD = {
    'be8_image': (ELF, ['--release']),
    'classic_layout': (ELF, ['--release']),
    'menu_layout': (ELF, ['--release']),
    'results_layout': (ELF, ['--release']),
    'cia_launch': (CIA, []),
}
ARGUMENTS = {'ppc_math': ['--fetch-reference']}   # downloads Dolphin's pinned, hash-checked sources the first time
SKIPPED = {
    'audio_decoder': 'needs an archived copy of a rejected decoder (--source)',
    'home_banner': 'needs hand-made banner art (build/home-menu/art)',
    'home_banner_texture': 'needs hand-made banner art (build/home-menu/art)',
    'home_cosmetic': 'needs archived banners (--baseline, --candidate)',
    'home_release': 'needs archived banner art (--approved-art)',
    'clamped_gpu': 'drives a running emulator',
    'render_rework_scene': 'drives a running emulator',
    'stereo_reuse_repeat': 'drives a running emulator',
}


def run(script):
    """(name, status, seconds, note): status is ok, FAIL or skipped."""
    name = script.stem.removeprefix('test_')
    arguments = ARGUMENTS.get(name, [])
    if name in SKIPPED:
        return name, 'skipped', 0.0, SKIPPED[name]
    if name in NEEDS_BUILD:
        needed, arguments = NEEDS_BUILD[name]
        if not (ROOT / needed).exists():
            return name, 'skipped', 0.0, f'needs a release build ({needed})'
    t0 = time.time()
    with open(OUT / f'{name}.log', 'w', encoding='utf-8') as log:
        try:
            code = subprocess.run([sys.executable, str(script), *arguments], cwd=ROOT, stdout=log,
                                  stderr=subprocess.STDOUT, timeout=600).returncode
        except subprocess.TimeoutExpired:
            log.write('\ntimed out\n')
            code = 1
    return name, 'ok' if code == 0 else 'FAIL', time.time() - t0, ''


def main(argv):
    scripts = sorted([*(ROOT / 'tools').glob('test_*.py'), *(ROOT / 'tests').glob('test_*.py')])
    if argv:
        unknown = set(argv) - {s.stem.removeprefix('test_') for s in scripts}
        if unknown:
            print('unknown test(s):', ', '.join(sorted(unknown)))
            return 2
        scripts = [s for s in scripts if s.stem.removeprefix('test_') in argv]
    OUT.mkdir(parents=True, exist_ok=True)
    t0 = time.time()
    with ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as pool:
        results = list(pool.map(run, scripts))
    for name, status, seconds, note in results:
        if status == 'FAIL':
            print(f'FAIL    {name} ({seconds:.1f} s)')
            for line in (OUT / f'{name}.log').read_text(encoding='utf-8', errors='replace').splitlines()[-15:]:
                print('    ' + line)
        elif status == 'skipped':
            print(f'skipped {name}: {note}')
    count = {s: sum(1 for r in results if r[1] == s) for s in ('ok', 'FAIL', 'skipped')}
    print(f"host tests: {count['ok']} passed, {count['FAIL']} failed, {count['skipped']} skipped in {time.time() - t0:.0f} s")
    return 1 if count['FAIL'] else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
