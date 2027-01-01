#!/bin/sh
# Every check to run before a merge, in Docker on this machine (no CI runs the port's tests).
#
#   docker/check.sh              # host tests and the PC-to-PC network and group play tests: about 4 minutes
#   docker/check.sh host [name]  # only the host tests (tools/run_host_tests.py), under a minute
#   docker/check.sh emulator     # build-dev, then group play and Slippi in the emulator: about half an hour
#   docker/check.sh all          # everything
#
# Prerequisite: docker/build.sh --slippi once, with MELEE_VOLUME=melee3ds-slippi-work (see docker/emu-test.sh).
# The host tests run on a copy of this checkout, with the toolchain, the disc and the last release build read from the
# work volume. The layout tests check that release build, which can be older than the checkout.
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
    docker run --rm -v "$VOLUME":/work:ro -v "$HERE/..":/repo:ro --entrypoint sh melee3ds-builder -ec '
        mkdir -p /tmp/repo/native-3ds
        ln -s /repo/src /tmp/repo/src
        cd /repo/native-3ds
        tar cf - --exclude=./build --exclude=./dist --exclude=./assets --exclude=./upstream --exclude=./references \
            --exclude=./.toolchain . | tar xf - -C /tmp/repo/native-3ds
        cd /tmp/repo/native-3ds
        mkdir -p build references
        for d in .toolchain upstream assets dist; do [ ! -e /work/src/$d ] || ln -s /work/src/$d $d; done
        for d in /work/src/references/*; do [ ! -e "$d" ] || ln -s "$d" references/; done
        [ ! -e /work/src/build/game-release ] || ln -s /work/src/build/game-release build/game-release
        [ ! -e /work/src/build/generated ] || cp -r /work/src/build/generated build/generated
        exec python3 tools/run_host_tests.py "$@"' sh "$@"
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

emulator() {
    step build-dev emu build-dev || { FAILED="$FAILED build-dev"; return; }
    step group-emulator python3 "$HERE/tools/group/run_azahar_suite.py" || FAILED="$FAILED group-emulator"
    step slippi-pair emu pair --games 2 --end-frame 900 & a=$!
    step slippi-menus emu run tools/slippi/ui/ui_test.py & b=$!
    wait $a || FAILED="$FAILED slippi-pair"
    wait $b || FAILED="$FAILED slippi-menus"
}

case "${1:-fast}" in
    host) shift; host "$@"; exit ;;
    fast) fast ;;
    emulator) emulator ;;
    all) fast; emulator ;;
    *) sed -n '2,14p' "$0" | sed 's/^# \{0,1\}//' >&2; exit 2 ;;
esac
if [ -n "$FAILED" ]; then echo "FAILED:$FAILED"; exit 1; fi
echo "All checks passed."
