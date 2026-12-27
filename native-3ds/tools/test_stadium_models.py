"""Pokemon Stadium's models in fewer draws (port/engine/stadium_models.c).

    python3 tools/test_stadium_models.py
"""
import subprocess
from build import ROOT,local_clang


def main():
    out=ROOT/'build/stadium-models';out.mkdir(parents=True,exist_ok=True)
    exe=out/'stadium_models_tests.exe'
    subprocess.run([local_clang(),'-std=gnu11','-O1','-g','-Wall','-Wextra','-Werror','-Wno-missing-field-initializers',
        '-DMP_STADIUM_MODELS_TEST',str(ROOT/'tests/stadium_models_tests.c'),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)


if __name__=='__main__':main()
