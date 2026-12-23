#!/bin/bash
# macOS builder: double-click, choose your Melee US v1.02 .iso, wait.
# Or from Terminal: ./"Build Melee CIA.command" /path/to/Melee.iso
# Everything it downloads stays in this folder. Running it again resumes.
set -euo pipefail
# A relative disc path means relative to where you ran this, not to this folder.
iso=${1:-}
case $iso in ""|/*) ;; *) iso=$PWD/$iso ;; esac
cd "$(dirname "$0")"

finish() {
    status=$?
    [ $status -eq 0 ] || echo "
The build stopped. The message above says why. Run this again to continue."
    [ -t 0 ] && read -r -p "Press Return to close." _
    exit $status
}
trap finish EXIT

xcode-select -p >/dev/null 2>&1 || { echo "First install Apple's command line tools: xcode-select --install"; exit 1; }
python3 -c 'import sys; sys.exit(sys.version_info < (3, 11, 4))' 2>/dev/null ||
    { echo "Python 3.11.4 or newer is needed: https://www.python.org/downloads/macos/"; exit 1; }

if [ ! -f assets/GALE01/manifest.json ]; then
    iso=${iso:-$(osascript -e 'POSIX path of (choose file with prompt "Choose your Melee US v1.02 .iso")')}
    [ -f "$iso" ] || { echo "Disc image not found: $iso"; exit 1; }
fi

# python.org's Python has no root certificates until told where macOS keeps them.
export SSL_CERT_FILE=${SSL_CERT_FILE:-/etc/ssl/cert.pem}

# --clear rebuilds a venv that was interrupted before pip was installed.
.toolchain/venv/bin/python -m pip --version >/dev/null 2>&1 || python3 -m venv --clear .toolchain/venv
py=.toolchain/venv/bin/python
"$py" -m pip install --quiet --disable-pip-version-check pillow numpy

"$py" tools/bootstrap.py --portable-mac
"$py" tools/bootstrap_home_menu.py --cia-only
"$py" tools/bootstrap_home_menu.py --diorama-only ||
    echo "The 3D banner tools did not download; the CIAs will use the 2D banner."

if [ ! -f assets/GALE01/manifest.json ]; then
    rm -rf assets/GALE01  # a half-finished extraction from an earlier run
    "$py" tools/assets.py extract "$iso" assets/GALE01
fi
rm -f build/generated/sysdolphin/baselib/{debug_font,sislib_font}.inc
"$py" tools/assets.py fonts assets/GALE01/sys/main.dol build/generated

"$py" tools/build_game.py --release
"$py" tools/build_game.py --release --profile fresh --skip-engine
"$py" tools/package_native.py --link
"$py" tools/package_cia.py --generated-banner
"$py" tools/package_cia.py --generated-banner --profile fresh
mkdir -p dist/native-alpha/cias
cp dist/home-menu/*.cia dist/native-alpha/cias/

echo "
Done. Copy the 3ds and cias folders to your SD card (merge, do not replace),
then install the CIAs with FBI."
open dist/native-alpha
