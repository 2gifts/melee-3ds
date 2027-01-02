#!/bin/sh
# Run the Slippi emulator tests (Azahar) inside Docker; nothing is installed on the host.
#
#   docker/emu-test.sh build-dev                  # compile the development (smoke) build into the work volume
#   docker/emu-test.sh pair [online_pair_test.py options]   # two emulated 3DSes play each other
#   docker/emu-test.sh net  [net_test.py options]            # fake-MM tests (pc-pair, pc-client, azahar DSX)
#   docker/emu-test.sh group [group_test.py options]         # group play between PC consoles (tools/group)
#   docker/emu-test.sh live [live_tests.py options]          # the renderer, menu and match tests in tools/ (--list)
#   docker/emu-test.sh run SCRIPT [args]          # any script from the repo, same environment
#   docker/emu-test.sh shell                      # a shell in the test container
#   docker/emu-test.sh --clean                    # remove the test images (the work volume is build.sh's)
#
# On Windows: docker\emu-test.cmd with the same arguments (emu-test.ps1). What runs inside the containers is shared:
# docker/container-build-dev.sh and docker/container-emu-test.sh.
#
# Prerequisite: docker/check.sh setup DISC has run once, so the work volume holds the toolchain and the extracted
# disc. build-dev then compiles the development build the tests need (it carries the test-input hooks; release
# builds do not). The first build-dev takes as long as
# a release build (an hour or more); later ones are incremental.
#
# Environment:
#   MELEE_VOLUME   work volume (default melee3ds-slippi-work)
#   MELEE_TEST_OUT where test logs and records land (default native-3ds/build/emu-test)
#   MELEE_GRAPHICS emulator renderer: opengl (default) or software
#   MELEE_CFL_RES  your console's CFL_Res.dat: every emulator profile installs it as the Mii resource title, so Mii
#                  heads render with real face parts instead of Azahar's stand-in (docker/cfl_res.sh)
#   MELEE_CFL_DB   a folder with your console's Mii files from shared extdata F000000B (CFL_DB.dat, ubll.lst, ...),
#                  mounted read-only; group_mii_test.py copies them into its profile instead of a generated database
#
# The test container is the stock linuxserver/azahar image (amd64 only, so it runs under Rosetta/QEMU on
# Apple Silicon). With opengl, Azahar runs as a Wayland client of a headless labwc compositor started in the
# container (Mesa llvmpipe, about full speed); with software, on Qt's offscreen platform with Azahar's own CPU
# rasterizer, which is about 1 engine frame a second in busy scenes such as the character select.
set -eu
BUILDER=melee3ds-builder
TESTIMG=linuxserver/azahar:latest
LIVEIMG=melee3ds-live-test
VOLUME=${MELEE_VOLUME:-melee3ds-slippi-work}
HERE=$(cd "$(dirname "$0")/.." && pwd)
OUT=${MELEE_TEST_OUT:-$HERE/build/emu-test}

case "${1:-}" in
    --clean)
        docker rmi "$LIVEIMG" "$TESTIMG" 2>/dev/null || true
        echo "Removed $LIVEIMG and $TESTIMG. The work volume $VOLUME and the $BUILDER image belong to build.sh (build.sh --clean)."
        exit 0 ;;
    build-dev)
        docker build -q -f "$HERE/docker/Dockerfile" -t "$BUILDER" "$HERE" >/dev/null
        exec docker run --rm -t -e MELEE_BUILD_ARGS -v "$VOLUME":/work -v "$HERE":/src:ro --entrypoint sh "$BUILDER" \
            /src/docker/container-build-dev.sh ;;
    pair) script=tools/slippi/online_pair_test.py ;;
    net) script=tools/slippi/net_test.py ;;
    run) script=${2:?run needs a script path (relative to the repo)}; shift ;;
    group) script=tools/group/group_test.py ;;
    live) script=tools/live_tests.py
        docker build -q --platform linux/amd64 -f "$HERE/docker/Dockerfile.live" -t "$LIVEIMG" "$HERE/docker" >/dev/null
        TESTIMG=$LIVEIMG ;;
    shell) script= ;;
    *) sed -n '2,12p' "$0" | sed 's/^# \{0,1\}//' >&2; exit 2 ;;
esac
shift

mkdir -p "$OUT"
. "$HERE/docker/cfl_res.sh"
CFL_RES_CIA=$(cfl_res_cia "$VOLUME" "$HERE")
CFL_DB_DIR=
if [ -n "${MELEE_CFL_DB:-}" ]; then
    [ -f "$MELEE_CFL_DB/CFL_DB.dat" ] || { echo "MELEE_CFL_DB: no CFL_DB.dat in $MELEE_CFL_DB" >&2; exit 2; }
    CFL_DB_DIR=$(cd "$MELEE_CFL_DB" && pwd)
fi
# /src is this checkout (read-only); the build products come from the work volume; the results go to /out.
exec docker run --rm -t --platform linux/amd64 --entrypoint sh \
    -e MELEE_GRAPHICS="${MELEE_GRAPHICS:-opengl}" \
    ${CFL_RES_CIA:+-v "$CFL_RES_CIA":/cfl-res.cia:ro -e MELEE_CFL_RES_CIA=/cfl-res.cia} \
    ${CFL_DB_DIR:+-v "$CFL_DB_DIR":/cfl-db:ro -e MELEE_CFL_DB_DIR=/cfl-db} \
    -v "$HERE":/src:ro \
    -v "$VOLUME":/work:ro \
    -v "$OUT":/out \
    "$TESTIMG" /src/docker/container-emu-test.sh ${script:+"$script"} "$@"
