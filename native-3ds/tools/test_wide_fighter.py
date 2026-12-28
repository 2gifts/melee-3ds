"""Fighters in the widescreen margins (port/engine/wide_fighter.c).

Compiles the production file with Melee's own visibility test, projection and
fighter draw callback, the last as tools/engine_overlays.py patches it, over
small stand-ins for the engine's types.

    python3 tools/test_wide_fighter.py
"""
import re,subprocess
from build import ROOT,local_clang
from engine_overlays import adapt

SRC=next(p for p in (ROOT/'upstream/melee/src',ROOT.parent/'src') if (p/'melee/ft/ftlib.c').is_file())


def function(text,name):
    """The definition of name, from its return type to its closing brace."""
    found=[m for m in re.finditer(r'^[^\n;={}#/ ][^\n;={}]*\b'+name+r'\([^;{}]*\)\s*\{',text,re.M)]
    assert len(found)==1,(name,len(found))
    start=found[0].start()
    return text[start:text.index('\n}',start)+3]


def main():
    out=ROOT/'build/wide-fighter';out.mkdir(parents=True,exist_ok=True)
    read=lambda path:(SRC/path).read_text(encoding='utf-8')
    vector=read('melee/lb/lbvector.c');camera=read('melee/cm/camera.c');lib=read('melee/ft/ftlib.c')
    draw=adapt(SRC/'melee/ft/ftdrawcommon.c').read_text(encoding='utf-8')
    display=(ROOT/'port/engine/display.c').read_text(encoding='utf-8')
    parts=[function(vector,'lbVector_8000E838'),function(vector,'lbVector_WorldToScreen')]
    parts+=[function(camera,n) for n in ('Camera_80030BBC','Camera_80030CD8','Camera_80030CFC')]
    parts+=[function(lib,'ftLib_80086A8C'),function(draw,'ftDrawCommon_80080E18')]
    parts+=[function(display,n) for n in ('mp_display_camera_width','stereo_margin','mp_display_camera_aspect')]
    (out/'melee_functions.inc').write_text('\n'.join(parts),encoding='utf-8')
    exe=out/'wide_fighter_tests.exe'
    subprocess.run([local_clang(),'-std=gnu11','-O1','-g','-Wall','-Wextra','-Werror','-Wno-unused-variable',
        '-Wno-unused-parameter','-I'+str(out),str(ROOT/'tests/wide_fighter_tests.c'),'-lm','-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)


if __name__=='__main__':main()
