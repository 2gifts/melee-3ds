"""Captured GX materials for the host tests of the material compilers."""
import json
from build import ROOT

CAPTURE=ROOT/'build/cpu-fallback-investigation/materials.json'


def materials():
    """(materials, source): a local trace's CPU fallbacks if there is one, else tests/fixtures.

    Each has its stage count, tev_configuration, color bytes, konst bytes and
    the two raster channels' alpha where it is constant (-1 where it varies)."""
    found=[]
    if CAPTURE.exists():
        trace=json.loads(CAPTURE.read_text())
        for key,_ in trace['usage']:
            m=trace['materials'][key];alpha=[]
            for ch in range(2):
                a=m['channel_configuration'][(2+ch)*6:(3+ch)*6]
                alpha.append(m['material'][ch*4+3]/255 if not a[0] and (a[2]==0 or not m['descriptors'][11+ch]) else -1)
            found.append((m['num_stages'][0],m['tev_configuration'],m['tev_color'],m['konst_color'],alpha))
        return found,trace['elf_sha256']
    fixtures=ROOT/'tests/fixtures'
    for m in [json.loads((fixtures/'cursor-material.json').read_text()),*json.loads((fixtures/'shield-materials.json').read_text())]:
        found.append((m['stages'],m['tev_configuration'],bytes.fromhex(m['tev_color']),bytes.fromhex(m['konst_color']),[-1,-1]))
    return found,'tests/fixtures'


def fixture_source(found):
    """The C initializers for the tests' Fixture array."""
    def row(values):return '{'+','.join(map(str,values))+'}'
    def stages(config):
        config=list(config)+[0]*(16*30-len(config))
        return '{'+','.join(row(config[i*30:(i+1)*30]) for i in range(16))+'}'
    return 'static const Fixture fixtures[]={'+','.join(
        '{'+','.join((str(count),stages(config),row(color),row(konst),row(alpha)))+'}'
        for count,config,color,konst,alpha in found)+'};\n'
