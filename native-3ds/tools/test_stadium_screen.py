"""Pokemon Stadium's big screen: its live views (port/engine/stadium_screen.c).

Compiles the production file with the stage's own capture callbacks, as
tools/engine_overlays.py patches them, over small stand-ins for the engine.

    python3 tools/test_stadium_screen.py
"""
import re,subprocess
from build import ROOT,local_clang
from engine_overlays import _adapt,adapt
from test_wide_fighter import SRC,function


def main():
    out=ROOT/'build/stadium-screen';out.mkdir(parents=True,exist_ok=True)
    stage=adapt(SRC/'melee/gr/grpstadium.c').read_text(encoding='utf-8')
    wrapper=re.search(r'typedef struct ImageDescWrapper \{.*?\} ImageDescWrapper;\n\n#define GET_WRAPPER[^\n]*\n',stage,re.S)[0]
    parts=[wrapper]+[function(stage,n) for n in ('mp_stadium_screen_mode','mp_stadium_transforming','grStadium_801D2FD0','grStadium_801D3084')]
    camera=adapt(SRC/'melee/cm/camera.c').read_text(encoding='utf-8')
    parts+=[function(camera,n) for n in ('Camera_8002AF68','Camera_8002A4AC','mp_stadium_screen_record')]
    # Drawing sets the camera object, and only then may the old view go in.
    assert re.search(r'    Camera_8002A4AC\(gobj\);\n    mp_stadium_screen_camera\(cobj\);\n',function(camera,'fn_800301D0'))
    assert re.search(r'callback\[game_camera.mode\]\(x\);\n    }\n    mp_stadium_screen_record\(\);\n',function(camera,'fn_8002F360'))
    (out/'stadium_functions.inc').write_text('\n'.join(parts),encoding='utf-8')
    exe=out/'stadium_screen_tests.exe'
    subprocess.run([local_clang(),'-std=gnu11','-O1','-g','-Wall','-Wextra','-Werror','-Wno-unused-parameter','-Wno-unused-variable',
        '-DMP_STADIUM_SCREEN_TEST','-I'+str(out),str(ROOT/'tests/stadium_screen_tests.c'),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
    # The modes and their random timers are the game's own: this overlay leaves
    # them alone (_adapt: without the other edit sets, which have their reasons).
    stage=_adapt(SRC/'melee/gr/grpstadium.c').read_text(encoding='utf-8')
    original=(SRC/'melee/gr/grpstadium.c').read_text(encoding='utf-8')
    for name in ('grStadium_801D2344','grStadium_801D2A60','grStadium_801D32D0'):
        assert function(stage,name)==function(original,name),name
    assert function(stage,'grStadium_801D2528').replace('    mp_stadium_screen_change();\n','')==function(original,'grStadium_801D2528')
    print('Stadium screen: mode selection and timers match the original')


if __name__=='__main__':main()
