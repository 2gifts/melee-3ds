#!/bin/sh
# Runs inside the builder image, started by emu-test.sh and emu-test.ps1 (build-dev): the development build, in the
# work volume.   /src   this checkout's native-3ds, read-only      /work   the work volume
set -eu
SRC=/work/src
[ -f $SRC/assets/GALE01/manifest.json ] || { echo "No extracted disc in the work volume; run docker/check.sh setup DISC first (Windows: docker\\check.cmd setup DISC)." >&2; exit 2; }
. /src/docker/volume-lock.sh
rsync -a --delete --exclude=.toolchain --exclude=build --exclude=dist --exclude=assets \
    --exclude=upstream --exclude=references --exclude=__pycache__ /src/ $SRC/
cd $SRC
python3 tools/bootstrap.py --portable-linux
# MELEE_BUILD_ARGS adds build_game.py flags (for example --profile fresh).
python3 tools/build_game.py --smoke --boot --render-worker --async-presentation \
    --build-dir build/game-opt --engine-build-dir build/engine-opt ${MELEE_BUILD_ARGS:-}
ls -la dist/3ds/melee/melee-development.3dsx build/game-opt/melee.elf
