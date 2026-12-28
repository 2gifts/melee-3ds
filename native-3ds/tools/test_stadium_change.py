"""What is drawn of Pokemon Stadium's changing terrains (port/engine/stadium_change.c).

    python3 tools/test_stadium_change.py
"""
import subprocess
from build import ROOT,local_clang


def main():
    out=ROOT/'build/stadium-change';out.mkdir(parents=True,exist_ok=True)
    exe=out/'stadium_change_tests.exe'
    subprocess.run([local_clang(),'-std=gnu11','-O1','-g','-Wall','-Wextra','-Werror','-Wno-missing-field-initializers',
        '-DMP_STADIUM_CHANGE_TEST',str(ROOT/'tests/stadium_change_tests.c'),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)


if __name__=='__main__':main()
