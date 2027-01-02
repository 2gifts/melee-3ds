#!/bin/sh
# Build Melee for the New 3DS inside Docker.
#   docker/build.sh /path/to/Melee-1.02.ciso [output-dir]            # both games
#   docker/build.sh --slippi /path/to/Melee-1.02.ciso [output-dir]   # both games, with the files for Slippi online play
# Cleanup afterwards:  docker/build.sh --clean
set -eu
IMAGE=melee3ds-builder
VOLUME=${MELEE_VOLUME:-melee3ds-work}
HERE=$(cd "$(dirname "$0")/.." && pwd)

if [ "${1:-}" = "--clean" ]; then
    # Listing first tells "not there" apart from "could not be removed".
    volumes=$(docker volume ls -q)
    images=$(docker image ls -q "$IMAGE")
    failed=0
    if printf '%s\n' "$volumes" | grep -Fxq -- "$VOLUME"; then
        if docker volume rm "$VOLUME" >/dev/null; then echo "Removed the $VOLUME volume."; else failed=1; fi
    else
        echo "There is no $VOLUME volume."
    fi
    if [ -n "$images" ]; then
        if docker rmi "$IMAGE" >/dev/null; then echo "Removed the $IMAGE image."; else failed=1; fi
    else
        echo "There is no $IMAGE image."
    fi
    # Older versions of the image lose their name when it is rebuilt.
    docker image prune -f --filter "label=$IMAGE" >/dev/null || failed=1
    [ "$failed" = 0 ] || echo "Not everything was removed. If a build is still running, stop it and try again." >&2
    echo "Your output folder is untouched."
    exit "$failed"
fi

SLIPPI=0
if [ "${1:-}" = "--slippi" ]; then
    SLIPPI=1
    shift
fi
[ $# -ge 1 ] || { echo "usage: $0 [--slippi] <melee .iso/.gcm/.ciso> [output-dir]  |  $0 --clean" >&2; exit 2; }
DISC=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
[ -f "$DISC" ] || { echo "Not a file: $1" >&2; exit 2; }
OUT=${2:-$HERE/../out}
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)

docker build -q -f "$HERE/docker/Dockerfile" -t "$IMAGE" "$HERE" >/dev/null
# In a foreground terminal, Ctrl-C only reaches the build with -it. Docker refuses
# -it in the background (build.sh ... &), so compare our process group with the
# terminal's. Without -it, --init passes signals on to every process in the build.
TTY=
if [ -t 0 ] && [ "$(ps -o pgid= -p $$ 2>/dev/null | tr -d ' ')" = "$(ps -o tpgid= -p $$ 2>/dev/null | tr -d ' ')" ]; then
    TTY=-it
fi
exec docker run --rm --init -e TINI_KILL_PROCESS_GROUP=1 $TTY \
    -e MELEE_WITH_SLIPPI="$SLIPPI" \
    -v "$VOLUME":/work \
    -v "$HERE":/src:ro \
    -v "$DISC":/input/game:ro \
    -v "$OUT":/out \
    "$IMAGE"
