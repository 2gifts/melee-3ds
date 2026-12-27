"""Which of Pokemon Stadium's flames and smoke puffs are drawn (port/engine/stadium_fire.c).

    python3 tools/test_stadium_fire.py
"""
import subprocess
from build import ROOT,local_clang


def main():
    out=ROOT/'build/stadium-fire';out.mkdir(parents=True,exist_ok=True)
    exe=out/'stadium_fire_tests.exe'
    for share,smoke in ((1,1),(2,2),(3,3),(1,2),(2,1)):
        subprocess.run([local_clang(),'-std=gnu11','-O1','-g','-Wall','-Wextra','-Werror','-DMP_STADIUM_FIRE_TEST',
            f'-DMP_STADIUM_FIRE_SHARE={share}',f'-DMP_STADIUM_SMOKE_SHARE={smoke}',str(ROOT/'tests/stadium_fire_tests.c'),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)


if __name__=='__main__':main()
