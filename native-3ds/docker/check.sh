#!/bin/sh
# Every check to run before a merge, in Docker on this machine (no CI runs the port's tests).
# On Windows: docker\check.cmd with the same arguments (check.ps1).
#
#   docker/check.sh              # host tests and the PC-to-PC network and group play tests: about 4 minutes
#   docker/check.sh host [name]  # only the host tests (tools/run_host_tests.py), under a minute; needs nothing else
#   docker/check.sh setup DISC   # once, for everything that reads the disc or a build: a release build from your disc
#   docker/check.sh emulator     # build-dev, then group play and Slippi in the emulator: about half an hour
#   docker/check.sh live         # build-dev, then the renderer, menu and match tests in the emulator
#   docker/check.sh all          # everything
#
# The host tests fetch the pinned compiler and sources themselves the first time; without setup, those that need the
# disc or a build are listed as skipped. They run on a copy of this checkout, with the disc and the last release build
# read from the work volume. The layout tests check that release build, which can be older than the checkout.
# Logs: native-3ds/build/emu-test/check (MELEE_TEST_OUT changes native-3ds/build/emu-test).
set -u
HERE=$(cd "$(dirname "$0")/.." && pwd)
VOLUME=${MELEE_VOLUME:-melee3ds-slippi-work}
MELEE_TEST_OUT=${MELEE_TEST_OUT:-$HERE/build/emu-test}
mkdir -p "$MELEE_TEST_OUT/check"
MELEE_TEST_OUT=$(cd "$MELEE_TEST_OUT" && pwd)
export MELEE_TEST_OUT
LOGS=$MELEE_TEST_OUT/check
FAILED=

host() {
    docker build -q -f "$HERE/docker/Dockerfile" -t melee3ds-builder "$HERE" >/dev/null || return 1
    docker run --rm -v "$VOLUME":/work -v "$HERE/..":/repo:ro --entrypoint sh melee3ds-builder \
        /repo/native-3ds/docker/container-prepare.sh || return 1
    docker run --rm -v "$VOLUME":/work:ro -v "$HERE/..":/repo:ro --entrypoint sh melee3ds-builder \
        /repo/native-3ds/docker/container-host-tests.sh "$@"
}

# step NAME COMMAND...: runs it, with its output in $LOGS/NAME.log
step() {
    name=$1; shift
    if "$@" >"$LOGS/$name.log" 2>&1; then echo "PASS  $name"; else echo "FAIL  $name ($LOGS/$name.log)"; return 1; fi
}
emu() { "$HERE/docker/emu-test.sh" "$@"; }

fast() {
    host || FAILED="$FAILED host"
    # Separate containers, so their ports do not meet.
    step group-pc emu run tools/group/run_pc_suite.py & a=$!
    step net-pc-pair emu net pc-pair & b=$!
    step net-pc-client emu net pc-client & c=$!
    wait $a || FAILED="$FAILED group-pc"
    wait $b || FAILED="$FAILED net-pc-pair"
    wait $c || FAILED="$FAILED net-pc-client"
}

build_dev() { step build-dev emu build-dev || { FAILED="$FAILED build-dev"; return 1; }; }

emulator() {
    step group-emulator python3 "$HERE/tools/group/run_azahar_suite.py" || FAILED="$FAILED group-emulator"
    step slippi-pair emu pair --games 2 --end-frame 900 & a=$!
    step slippi-menus emu run tools/slippi/ui/ui_test.py & b=$!
    wait $a || FAILED="$FAILED slippi-pair"
    wait $b || FAILED="$FAILED slippi-menus"
}

live() { step live emu live || FAILED="$FAILED live"; }

case "${1:-fast}" in
    host) shift; host "$@"; exit ;;
    setup) shift
        [ $# -eq 1 ] || { echo "usage: $0 setup DISC (your Melee US v1.02 .iso, .gcm or .ciso)" >&2; exit 2; }
        MELEE_VOLUME=$VOLUME exec "$HERE/docker/build.sh" --slippi "$1" "$MELEE_TEST_OUT/release" ;;
    fast) fast ;;
    emulator) build_dev && emulator ;;
    live) build_dev && live ;;
    all) fast; build_dev && { emulator; live; } ;;
    *) sed -n '2,16p' "$0" | sed 's/^# \{0,1\}//' >&2; exit 2 ;;
esac
if [ -n "$FAILED" ]; then echo "FAILED:$FAILED"; exit 1; fi
echo "All checks passed."
