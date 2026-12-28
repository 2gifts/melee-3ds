"""Runs of particle quads take a short path through port/engine/gx.c.

    python3 tools/test_repeat_primitives.py
"""
import subprocess
from build import ROOT,local_clang,prepare,common_flags


def main():
    out=ROOT/'build/repeat-primitives';out.mkdir(parents=True,exist_ok=True)
    exe=out/'repeat_primitive_tests.exe'
    subprocess.run([local_clang(),*common_flags(),'-w','-DMP_GAME_ABI','-fno-short-enums','-DMP_CLAMPED_SHADE',
        *prepare(),'-I'+str(ROOT/'port/engine'),str(ROOT/'tests/repeat_primitive_tests.c'),
        '-lm','-Wl,--gc-sections','-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)


if __name__=='__main__':main()
