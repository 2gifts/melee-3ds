"""Textures prepared before their first draw (port/3ds/texture_warm.h).

Compiles the renderer's own texture cache and decoder, taken from renderer.c,
and compares what the background path stores with what texture() stores. Also
the terrain's texture list (port/engine/stage_textures.c).

    python3 tools/test_texture_warm.py
"""
import subprocess
from build import ROOT,sanitizer_cc


def main():
    source=(ROOT/'port/3ds/renderer.c').read_text(encoding='utf-8')
    def part(begin,end):
        assert source.count(begin)==1,(begin,source.count(begin))
        start=source.index(begin);return source[start:source.index(end,start)]
    decoder=part('static u32 rgba(','static void texture_remove(unsigned i);\n#include "texture_vram.h"')
    cache=part('static void texture_remove(unsigned i){','void mp_native_texture_dirty(')
    upload=part('/* Decode a GX texture into native tiles','/* The worker: below every other thread')
    texture=part('static Texture*texture(const Draw*d)\n{','int mp_renderer_init(')
    # The renderer's texture addresses are 32-bit; the host's may not be.
    address='texture_input(unsigned address,';assert decoder.count(address)==1
    decoder=decoder.replace(address,'texture_input(uintptr_t address,')
    generated=ROOT/'build/generated';generated.mkdir(parents=True,exist_ok=True)
    (generated/'texture_warm_renderer.inc').write_text(decoder+cache+upload+texture,encoding='utf-8')
    for name,flags in (('address',['-fsanitize=address,undefined']),('thread',['-fsanitize=thread'])):
        exe=ROOT/f'build/texture-warm-tests-{name}.exe'
        subprocess.run([sanitizer_cc(),'-std=gnu11','-O1','-g','-Wall','-Wextra','-Wno-format','-Wno-pointer-to-int-cast',
            '-Wno-unused-function','-Wno-misleading-indentation',*flags,'-I'+str(generated),'-I'+str(ROOT/'port/3ds'),
            str(ROOT/'tests/texture_warm_tests.c'),'-lpthread','-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)


if __name__=='__main__':main()
