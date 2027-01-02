"""The AUTO frame rate (port/3ds/frame_rate.h): which late frames cap it at 30,
by the work they took (port/3ds/frame_work.h).

    python3 tools/test_frame_rate.py
"""
import subprocess
from build import ROOT,local_clang


def main():
    exe=ROOT/'build/frame-rate-tests.exe';exe.parent.mkdir(exist_ok=True)
    subprocess.run([local_clang(),'-std=gnu11','-O1','-g','-Wall','-Wextra','-Wno-misleading-indentation','-Werror',str(ROOT/'tests/frame_rate_tests.c'),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)


if __name__=='__main__':main()
