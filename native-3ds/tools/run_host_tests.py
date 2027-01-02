"""Run every tools/test_*.py and tests/test_*.py that needs no emulator, several at once.

    python3 tools/run_host_tests.py [name ...]     # names as in test_NAME.py; default: all
    docker/check.sh host                           # the same in Docker, on a copy of the checkout
    docker\\check.cmd host                         # and on Windows

A test whose files are not there is listed as skipped, with what to run to get them (NEEDS). Each test's output:
build/host-tests/<name>.log.
"""
import os
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build/host-tests'
SOURCES = 'the pinned sources: python tools/bootstrap.py'
COMPILER = 'the pinned compiler: python tools/bootstrap.py --portable-windows (or --portable-linux)'
DISC = 'your disc: docker/check setup DISC, or tools/assets.py extract'
BUILD = 'a release build: docker/check setup DISC, or tools/build_game.py --release'
CIA = 'a packaged build: docker/check setup DISC, or tools/package_cia.py --generated-banner'
ELF = 'build/game-release/melee-linked.elf'
BANNER = 'build/home-menu/diorama-unlocked/banner.cgfx'
# what is missing, one of its files, and the tests that read it
NEEDS = [
    (SOURCES, 'upstream/melee/src', 'audio_decoder bottom_css character_lookup collision_contacts effect_params '
     'item_optional_inputs item_table particle_cleanup particle_view player_mapping repeat_primitives stadium_screen '
     'stream_wait venom_tables'),
    (SOURCES, 'references/citro3d/source', 'async_renderqueue uniform_dispatch'),
    (COMPILER, '.toolchain/llvm-mingw-*', 'be8_object ppc_math'),
    (DISC, 'assets/GALE01/sys/main.dol', 'bottom_screen character_lookup damage_return kirby_visibility player_mapping '
     'stage_returns venom_tables'),
    (BUILD, ELF, 'be8_image classic_layout menu_layout results_layout'),
    (CIA, 'dist/home-menu/melee-3ds.cia', 'cia_launch'),
    (CIA, BANNER, 'home_banner home_banner_texture'),
]
ARGUMENTS = {
    'ppc_math': ['--fetch-reference'],   # downloads Dolphin's pinned, hash-checked sources the first time
    'be8_image': ['--release'],
    'classic_layout': ['--release'],
    'menu_layout': ['--release'],
    'results_layout': ['--release'],
    'home_banner': [BANNER],
    'home_banner_texture': ['--art', 'build/home-menu/diorama'],
}
# Not run here. The two banner tests compare files only the port's first author has, for the hand-made banner that
# package_cia.py takes with --art; the banner builds make now is checked by home_banner and home_banner_texture.
SKIPPED = {
    'home_cosmetic': 'needs the hand-made banners it compares (--baseline, --candidate)',
    'home_release': 'needs the hand-made, console-tested banner (--approved-art)',
    'clamped_gpu': 'needs the emulator: docker/emu-test live',
    'render_rework_scene': 'needs the emulator and a build with tools/build_game.py --render-rework',
    'stereo_reuse_repeat': 'needs the emulator: docker/emu-test live',
}


def missing(name):
    """What a test needs that is not there, or None."""
    for what, file, names in NEEDS:
        if name in names.split() and not any(ROOT.glob(file)):
            return what
    return None


def run(script):
    """(name, status, seconds, note): status is ok, FAIL or skipped."""
    name = script.stem.removeprefix('test_')
    arguments = ARGUMENTS.get(name, [])
    if name in SKIPPED:
        return name, 'skipped', 0.0, SKIPPED[name]
    what = missing(name)
    if what:
        return name, 'skipped', 0.0, 'needs ' + what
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
