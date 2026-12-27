"""Which of Pokemon Stadium's flames are drawn (port/engine/stadium_fire.c).

    python3 tools/test_stadium_fire.py
"""
import subprocess
from build import ROOT,local_clang


def main():
    out=ROOT/'build/stadium-fire';out.mkdir(parents=True,exist_ok=True)
    exe=out/'stadium_fire_tests.exe'
    for share in (1,2,3):
        subprocess.run([local_clang(),'-std=gnu11','-O1','-g','-Wall','-Wextra','-Werror','-DMP_STADIUM_FIRE_TEST',
            f'-DMP_STADIUM_FIRE_SHARE={share}',str(ROOT/'tests/stadium_fire_tests.c'),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)


if __name__=='__main__':main()
