#!/bin/sh
# Runs inside the emulator image, started by emu-test.sh and emu-test.ps1: SCRIPT [args], or a shell without one.
#   /src    this checkout's native-3ds, read-only      /work   the work volume, read-only      /out   the results
# Everything else the tests write (emulator profiles, PC tools) goes to the container's /tmp.
set -eu
export PYTHONDONTWRITEBYTECODE=1 CC=gcc MELEE_TEST_OUT=/out MELEE_EMU_DIR=/tmp/azahar
export MELEE_TOOLS_DIR=/tmp/slippi-tools MELEE_GROUP_TOOLS_DIR=/tmp/group-tools
export MELEE_GAME_FILES=/work/src/dist/native-alpha/3ds/melee/files
export MELEE_SLIPPI_FILES=/work/src/dist/native-alpha/3ds/melee/slippi/files
export MELEE_DSX=/work/src/dist/3ds/melee/melee-development.3dsx MELEE_ELF=/work/src/build/game-opt/melee.elf
cd /src
[ $# -gt 0 ] || exec sh
# opengl needs a display: a headless labwc (the image's own Wayland compositor).
if [ "${MELEE_GRAPHICS:=opengl}" = opengl ]; then
    mkdir -p /tmp/wl && chmod 700 /tmp/wl
    XDG_RUNTIME_DIR=/tmp/wl WLR_BACKENDS=headless WLR_LIBINPUT_NO_DEVICES=1 WLR_RENDERER=pixman labwc >/tmp/labwc.log 2>&1 &
    sleep 2
    export MELEE_QT_PLATFORM=wayland WAYLAND_DISPLAY=/tmp/wl/wayland-0
fi
export MELEE_GRAPHICS
if [ "$1" != tools/live_tests.py ]; then   # it uses none of the PC tools
    python tools/slippi/build_tools.py
    python tools/group/build_tools.py
fi
exec python "$@"
