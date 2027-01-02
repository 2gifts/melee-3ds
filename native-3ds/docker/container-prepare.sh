#!/bin/sh
# Runs inside the builder image, started by check.sh and check.ps1: fetches what the host tests read besides this
# checkout (the pinned compiler, SDK and sources; no disc) into the work volume, unless it is there already.
#   /repo   this repository, read-only      /work   the work volume
set -eu
SRC=/work/src
READY=$SRC/.toolchain/host-tests-ready
cd /repo/native-3ds
WANT=$(cat upstream.lock.json toolchain.lock.json tools/bootstrap.py tests/fixtures/frsqrte.json | sha256sum)
# The marker says what was fetched last from here; another checkout's build can have put other revisions there since.
ready() {
    [ "$(cat "$READY" 2>/dev/null)" = "$WANT" ] && PYTHONDONTWRITEBYTECODE=1 PYTHONPATH=tools python3 - "$SRC" <<'PY'
import json, sys
from pathlib import Path
from bootstrap import checkout_problem
volume = Path(sys.argv[1])
tools = json.load(open('toolchain.lock.json'))
pinned = {'upstream/melee': json.load(open('upstream.lock.json'))['commit'], 'references/citro3d': tools['citro3d_commit'],
          'references/cfl-mii': tools['cfl_mii_commit'], 'references/3dstools': tools['3dstools_commit'],
          'references/picasso': tools['picasso_commit']}
sys.exit(any(not (volume / path).exists() or checkout_problem(volume / path, commit) for path, commit in pinned.items()))
PY
}
if ready; then exit 0; fi
. docker/volume-lock.sh
if ready; then exit 0; fi        # what we waited for was this
echo "Fetching the pinned compiler and sources for the tests (about 1 GB the first time)..."
mkdir -p "$SRC/.toolchain" "$SRC/upstream" "$SRC/references" /tmp/repo/native-3ds
# A checkout of its own, so the port's source that build.sh keeps in the volume stays as its last build left it. The
# compiler and the pinned sources are shared with it.
cp -r tools tests port ./*.json /tmp/repo/native-3ds/
cd /tmp/repo/native-3ds
for d in .toolchain upstream references; do ln -s "$SRC/$d" "$d"; done
MELEE_REPLACE_CHECKOUTS=1 python3 tools/bootstrap.py --portable-linux
python3 tools/test_ppc_math.py --fetch-reference
echo "$WANT" > "$READY"
