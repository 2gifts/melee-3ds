#!/bin/sh
# Runs inside the builder image, started by check.sh and check.ps1: tools/run_host_tests.py on a copy of this checkout,
# with the toolchain, the disc and the last release build read from the work volume.
#   /repo   this repository, read-only      /work   the work volume, read-only
set -eu
mkdir -p /tmp/repo/native-3ds
ln -s /repo/src /tmp/repo/src
cd /repo/native-3ds
tar cf - --exclude=./build --exclude=./dist --exclude=./assets --exclude=./upstream --exclude=./references \
    --exclude=./.toolchain . | tar xf - -C /tmp/repo/native-3ds
cd /tmp/repo/native-3ds
mkdir -p build references
for d in .toolchain upstream assets dist; do [ ! -e /work/src/$d ] || ln -s /work/src/$d $d; done
for d in /work/src/references/*; do [ ! -e "$d" ] || ln -s "$d" references/; done
for d in game-release home-menu; do [ ! -e /work/src/build/$d ] || ln -s /work/src/build/$d build/$d; done
[ ! -e /work/src/build/generated ] || cp -r /work/src/build/generated build/generated
exec python3 tools/run_host_tests.py "$@"
