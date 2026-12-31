"""Particles run in the same order whichever frames a console draws.

    python3 tools/test_particle_order.py

Uses the engine's own particleSort (psdisp.c) and the port's mp_particles_sort (tools/slippi_edits/determinism.py)."""
import os
import subprocess
from pathlib import Path
from slippi_edits.determinism import PARTICLE_SORT

ROOT=Path(__file__).resolve().parents[1]


def main():
    places=[os.environ.get('MELEE_UPSTREAM_SRC',''),ROOT/'upstream/melee/src',ROOT.parent/'src']
    source=next(p for p in (Path(x)/'sysdolphin/baselib/psdisp.c' for x in places if x) if p.is_file()).read_text(encoding='utf-8')
    start=source.index('HSD_Particle* particleSort(');end=source.index('\n}\n',start)+3
    out=ROOT/'build/particle-order';out.mkdir(parents=True,exist_ok=True)
    (out/'particle_sort.inc').write_text(source[start:end]+'\n'+PARTICLE_SORT,encoding='utf-8')
    exe=out/'particle_order_tests.exe'
    subprocess.run([os.environ.get('CC','cc'),'-std=gnu11','-O1','-g','-Wall','-Wextra','-Wno-unused-but-set-variable',
        '-fsanitize=address,undefined','-fno-sanitize-recover=undefined',
        '-I'+str(out),str(ROOT/'tests/particle_order_tests.c'),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True,env=dict(os.environ,ASAN_OPTIONS='detect_leaks=0'))


if __name__=='__main__':main()
