"""Writes port/3ds/slippi/slippi_roots.c: the certificate authorities the
matchmaking connection trusts, taken from a PEM bundle and checked against the
SHA-256 fingerprints below.

    python tools/slippi/make_roots.py [/etc/ssl/certs/ca-certificates.crt]

matchmaking.slippi.gg's certificate comes from Google Trust Services (GTS Root
R1). Its other roots and Let's Encrypt's are here in case that changes.
"""
import base64
import hashlib
import re
import sys
from pathlib import Path

ROOTS = {
    'd947432abde7b7fa90fc2e6b59101b1280e0e1c7e4e40fa3c6887fff57a7f4cf': 'GTS Root R1',
    '34d8a73ee208d9bcdb0d956520934b4e40e69482596e8b6f73c8426b010a6f48': 'GTS Root R3',
    '349dfa4058c5e263123b398ae795573c4e1313c83fe68f93556cd5e8031b3c7d': 'GTS Root R4',
    '96bcec06264976f37460779acf28c5a7cfe8a3c0aae11a8ffcee05c0bddf08c6': 'ISRG Root X1',
    '69729b8e15a86efc177a57afb7171dfc64add28c2fca8cf1507e34453ccb1470': 'ISRG Root X2',
}
OUT = Path(__file__).resolve().parents[2] / 'port/3ds/slippi/slippi_roots.c'


def main():
    bundle = Path(sys.argv[1] if len(sys.argv) > 1 else '/etc/ssl/certs/ca-certificates.crt').read_text()
    found = {}
    for pem in re.findall(r'-----BEGIN CERTIFICATE-----.*?-----END CERTIFICATE-----', bundle, re.S):
        der = base64.b64decode(''.join(pem.splitlines()[1:-1]))
        found[hashlib.sha256(der).hexdigest()] = pem
    missing = [name for h, name in ROOTS.items() if h not in found]
    if missing:
        sys.exit(f'not in the bundle: {", ".join(missing)}')
    lines = ['/* Written by tools/slippi/make_roots.py: do not edit. */', '#include "slippi_stream.h"', '',
             'const char slippi_root_certificates[] =']
    for h, name in ROOTS.items():
        lines.append(f'    /* {name}, SHA-256 {h} */')
        lines += [f'    "{line}\\n"' for line in found[h].splitlines()]
    lines[-1] += ';'
    lines.append('const unsigned slippi_root_certificates_size = sizeof(slippi_root_certificates);')
    OUT.write_text('\n'.join(lines) + '\n', encoding='utf-8')
    print(OUT)


if __name__ == '__main__':
    main()
