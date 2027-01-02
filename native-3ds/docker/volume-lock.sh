# Sourced by what writes to the work volume (entrypoint.sh, container-build-dev.sh, container-prepare.sh), so that two
# of them never do so at once. The lock goes when the script ends, however it ends.
exec 9>/work/.lock
if ! flock -n 9; then
    echo "Another build is using this work volume; waiting for it (or stop, and choose another with MELEE_VOLUME)..."
    flock 9
fi
