"""Fetch pinned source; optionally set up the tested portable Windows toolchain.

Normal builds use an installed devkitPro 3ds-dev toolchain. --portable-windows
downloads LLVM plus SDK libraries from the official devkitPro Docker image.
All downloads and extracted files stay inside this workspace.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
import tempfile
import zipfile

from fetch import fetch, fetch_to

ROOT = Path(__file__).resolve().parents[1]


def run(*args):
    subprocess.run(list(map(str,args)),cwd=ROOT,check=True)


def checkout(url, commit, path):
    if path.exists():
        # A folder copied in by hand is not a checkout (and git would report
        # this repository's revision for it).
        if not (path/".git").exists():
            raise RuntimeError(f"Existing {path} is not a git checkout; delete it and run bootstrap again")
        rev = subprocess.check_output(["git","-C",str(path),"rev-parse","HEAD"],text=True).strip()
        if rev != commit:
            raise RuntimeError(f"Existing {path} has revision {rev}, not the pinned {commit}; "
                               "delete it and run bootstrap again (it was left unchanged)")
        return
    # Renamed into place only when complete, so an interrupted run can retry.
    path.parent.mkdir(parents=True,exist_ok=True)
    tmp = Path(tempfile.mkdtemp(prefix=path.name+".partial-",dir=path.parent))
    run("git","clone","--no-checkout","--filter=blob:none",url,tmp)
    run("git","-C",tmp,"checkout","--detach",commit)
    tmp.rename(path)


def download(url, dest, sha256, headers=None):
    if dest.exists():
        with dest.open("rb") as f:
            if hashlib.file_digest(f,"sha256").hexdigest() == sha256.lower():
                return
        # Damaged (an interrupted copy, a disk error): fetch it again.
        print(f"Downloading {dest.name} again: the saved copy is damaged")
        dest.unlink()
    dest.parent.mkdir(parents=True,exist_ok=True)
    tmp = dest.with_suffix(dest.suffix+".partial")
    fetch_to(url,tmp,headers,timeout=60)
    with tmp.open("rb") as f:
        if hashlib.file_digest(f,"sha256").hexdigest() != sha256.lower():
            tmp.unlink()
            raise RuntimeError(f"Download checksum mismatch: {dest.name}")
    tmp.replace(dest)


def mac_compiler(local, lock):
    directory = local/lock["mac_llvm_directory"]
    if not directory.exists():
        archive = local/"downloads/llvm-mingw.tar.xz"
        download(lock["mac_llvm_url"],archive,lock["mac_llvm_sha256"])
        # Unpacked aside and renamed, so a half-unpacked compiler is never used.
        partial = local/"llvm.partial"
        shutil.rmtree(partial,ignore_errors=True)
        with tarfile.open(archive) as t:
            t.extractall(partial,filter="data")
        (partial/directory.name).rename(directory)
        shutil.rmtree(partial)
        archive.unlink()
    return directory/"bin/clang"


def windows_compiler(local, lock):
    archive = local/"downloads/llvm-mingw.zip"
    download(lock["llvm_url"],archive,lock["llvm_sha256"])
    compiler = local/lock["llvm_directory"]/"bin/clang.exe"
    if not compiler.exists():
        with zipfile.ZipFile(archive) as z:
            for item in z.infolist():
                dest = (local/item.filename).resolve()
                if not dest.is_relative_to(local.resolve()):
                    raise RuntimeError("Zip path escapes toolchain directory")
            z.extractall(local)
    return compiler


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--portable-windows",action="store_true")
    ap.add_argument("--portable-mac",action="store_true",help="Same pinned toolchain on macOS")
    args = ap.parse_args()
    lock = json.loads((ROOT/"upstream.lock.json").read_text())
    checkout(lock["repository"],lock["commit"],ROOT/"upstream/melee")
    # Release builds link an adapted copy of this exact Citro3D render queue
    # (tools/async_renderqueue.py checks the source's hash).
    tools = json.loads((ROOT/"toolchain.lock.json").read_text())
    checkout(tools["citro3d_repository"],tools["citro3d_commit"],ROOT/"references/citro3d")
    if not (args.portable_windows or args.portable_mac):
        print("Pinned Melee source ready. Use devkitPro 3ds-dev to build.")
        return
    mac = args.portable_mac
    if mac and sys.platform != "darwin":
        ap.error("--portable-mac only works on macOS")
    if not mac and os.name != "nt":
        ap.error("Use --portable-mac on macOS, or an installed devkitPro toolchain on Linux")
    lock = json.loads((ROOT/"toolchain.lock.json").read_text())
    local = ROOT/".toolchain"
    compiler = mac_compiler(local,lock) if mac else windows_compiler(local,lock)
    # The host tools: llvm-mingw's clang targets Windows, so macOS uses Apple's.
    exe = "" if mac else ".exe"
    host = ["/usr/bin/clang++","-O2"] if mac else [compiler.with_name("clang++.exe"),"-O2","-static"]
    layer = local/"downloads/devkitarm-layer.tar.gz"
    if not layer.exists():
        request = "https://auth.docker.io/token?service=registry.docker.io&scope=repository:devkitpro/devkitarm:pull"
        token = json.loads(fetch(request,timeout=30))["token"]
        download("https://registry-1.docker.io/v2/devkitpro/devkitarm/blobs/"+lock["sdk_layer"],
                 layer,lock["sdk_layer"].split(":")[1],{"Authorization":"Bearer "+token})
    run(os.sys.executable,ROOT/"tools/extract_sdk.py",layer,local/"devkitpro")
    source = ROOT/"references/3dstools"
    checkout(lock["3dstools_repository"],lock["3dstools_commit"],source)
    (local/"bin").mkdir(exist_ok=True)
    run(*host,source/"src/3dsxtool.cpp",source/"src/romfs.cpp","-o",local/("bin/3dsxtool"+exe))
    shader_source = ROOT/"references/picasso"
    checkout(lock["picasso_repository"],lock["picasso_commit"],shader_source)
    run(*host,
        '-DPACKAGE_STRING="picasso '+lock["picasso_commit"][:8]+'"',
        shader_source/"source/picasso_assembler.cpp",
        shader_source/"source/picasso_frontend.cpp","-o",local/("bin/picasso"+exe))
    print("Portable toolchain ready. Extract your GALE01 v1.02 assets and fonts, then run python tools/build_game.py --release")


if __name__ == "__main__":
    main()
