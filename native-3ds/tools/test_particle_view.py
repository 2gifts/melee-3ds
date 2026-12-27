"""Particles outside the picture (port/engine/particle_view.c).

    python3 tools/test_particle_view.py
"""
import subprocess
from build import ROOT,local_clang,prepare,common_flags


def main():
    out=ROOT/'build/particle-view';out.mkdir(parents=True,exist_ok=True)
    exe=out/'particle_view_tests.exe'
    subprocess.run([local_clang(),*common_flags(),'-w','-DMP_GAME_ABI','-fno-short-enums',*prepare(),
        '-I'+str(ROOT/'port/engine'),str(ROOT/'tests/particle_view_tests.c'),'-lm','-Wl,--gc-sections','-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)


if __name__=='__main__':main()
