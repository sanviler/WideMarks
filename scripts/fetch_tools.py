#!/usr/bin/env python3
# WideMarks: downloads the third-party tools shipped next to the game and lays them out in <out>/tools.
# Used by the release workflow (.github/workflows/build.yml); a developer can run it to test a package locally.
#
#   python scripts/fetch_tools.py <windows|linux|macos> <out folder>
#
#   tools/tcc        TinyCC 0.9.27 (LGPL-2.1): compiles the game code at the first start. Windows: the official
#                    win64 binaries; Linux: the Ubuntu package (0.9.27 from source crashes on current systems); the
#                    source (official archive / Ubuntu source package) is shipped in tools/tcc/source (LGPL). macOS: TinyCC 0.9.27 has no macOS support, the game uses Apple's
#                    Command Line Tools instead.
#   tools/realesrgan Real-ESRGAN ncnn Vulkan 0.2.5.0 (BSD-3-Clause) with the two models the first start uses.
#
# Only what the game runs is copied (no demo images or videos). The licences go next to each tool.
# SPDX-License-Identifier: GPL-3.0-or-later
import hashlib
import io
import os
import shutil
import stat
import subprocess
import sys
import tarfile
import urllib.request
import zipfile

TCC_VERSION = "0.9.27"
TCC_WIN64 = "https://download.savannah.gnu.org/releases/tinycc/tcc-0.9.27-win64-bin.zip"
TCC_WIN64_SHA256 = "34a721949a2583fdff725312da092fa0f5f1f284b702e6f811c6954714faabb2"
TCC_SOURCE = "https://download.savannah.gnu.org/releases/tinycc/tcc-0.9.27.tar.bz2"
ESRGAN = "https://github.com/xinntao/Real-ESRGAN/releases/download/v0.2.5.0/realesrgan-ncnn-vulkan-20220424-%s.zip"
ESRGAN_PLATFORM = {"windows": "windows", "linux": "ubuntu", "macos": "macos"}
ESRGAN_MODELS = ["realesr-animevideov3-x4.bin", "realesr-animevideov3-x4.param",
                 "realesrgan-x4plus.bin", "realesrgan-x4plus.param"]
LICENCES = {
    "realesrgan/LICENSE-Real-ESRGAN.txt": "https://raw.githubusercontent.com/xinntao/Real-ESRGAN/v0.2.5.0/LICENSE",
    "realesrgan/LICENSE-ncnn.txt": "https://raw.githubusercontent.com/Tencent/ncnn/20220420/LICENSE.txt",
    "realesrgan/LICENSE-Real-ESRGAN-ncnn-vulkan.txt": "https://raw.githubusercontent.com/xinntao/Real-ESRGAN-ncnn-vulkan/master/LICENSE",
}


def get(url):
    print("download", url, flush=True)
    with urllib.request.urlopen(url, timeout=120) as r:
        data = r.read()
    print("  %d bytes, sha256 %s" % (len(data), hashlib.sha256(data).hexdigest()), flush=True)
    return data


def make_exec(path):
    os.chmod(path, os.stat(path).st_mode | stat.S_IXUSR | stat.S_IXGRP | stat.S_IXOTH)


def tcc_windows(tools, source):
    data = get(TCC_WIN64)
    if hashlib.sha256(data).hexdigest() != TCC_WIN64_SHA256:
        sys.exit("tcc-0.9.27-win64-bin.zip: unexpected SHA-256 (the file on the server has changed)")
    dest = os.path.join(tools, "tcc")
    with zipfile.ZipFile(io.BytesIO(data)) as z:
        for n in z.namelist():
            if not n.startswith("tcc/") or n.endswith("/"):
                continue
            rel = n[4:]
            if rel.startswith(("examples/", "doc/", "i386-")):      # 32-bit compiler, examples and docs: not used
                continue
            out = os.path.join(dest, rel)
            os.makedirs(os.path.dirname(out), exist_ok=True)
            with open(out, "wb") as f:
                f.write(z.read(n))
    ship_tcc_source(dest, source)


def tcc_linux(tools, work):
    # TinyCC 0.9.27 built from the release tarball crashes (segmentation fault) on current Linux systems, even on
    # a ten-line file. The Ubuntu package (0.9.27 plus the fixes of its git tree, built and tested by the
    # distribution) works: its binary and runtime files are shipped, with the complete Ubuntu source package.
    # Needs apt with deb-src enabled (the workflow does it); the package is built for this runner's Ubuntu.
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)
    subprocess.check_call(["apt-get", "download", "tcc"], cwd=work)
    deb = [f for f in os.listdir(work) if f.startswith("tcc_") and f.endswith(".deb")][0]
    pkg = os.path.join(work, "pkg")
    subprocess.check_call(["dpkg-deb", "-x", deb, pkg], cwd=work)
    version = subprocess.check_output(["dpkg-deb", "-f", deb, "Version"], cwd=work).decode().strip()
    dest = os.path.join(tools, "tcc")
    os.makedirs(os.path.join(dest, "bin"))
    shutil.copy2(os.path.join(pkg, "usr", "bin", "tcc"), os.path.join(dest, "bin", "tcc"))
    make_exec(os.path.join(dest, "bin", "tcc"))
    libdir = [os.path.join(r, d) for r, ds, _ in os.walk(os.path.join(pkg, "usr", "lib")) for d in ds if d == "tcc"][0]
    shutil.copytree(libdir, os.path.join(dest, "lib", "tcc"))
    # LGPL-2.1: the licence and the complete source of the binary
    src = os.path.join(dest, "source")
    os.makedirs(src)
    subprocess.check_call(["apt-get", "source", "--download-only", "tcc=" + version], cwd=src)
    for f in os.listdir(pkg + "/usr/share/doc/tcc") if os.path.isdir(pkg + "/usr/share/doc/tcc") else []:
        if f == "copyright":
            shutil.copy2(os.path.join(pkg, "usr", "share", "doc", "tcc", f), os.path.join(dest, "copyright-debian.txt"))
    with open(os.path.join(dest, "README.txt"), "w", newline="\n") as o:
        o.write("TinyCC %s, Ubuntu package (https://bellard.org/tcc/), GNU LGPL 2.1 (COPYING).\n"
                "WideMarks runs it at the first start to compile the game code on this computer.\n"
                "The complete source of this binary is in source/ (Ubuntu source package tcc %s).\n" % (version, version))


def ship_tcc_source(dest, source):
    # LGPL-2.1: the licence and the complete source of the binaries go with them
    os.makedirs(os.path.join(dest, "source"), exist_ok=True)
    with open(os.path.join(dest, "source", "tcc-%s.tar.bz2" % TCC_VERSION), "wb") as f:
        f.write(source)
    with tarfile.open(fileobj=io.BytesIO(source), mode="r:bz2") as t:
        f = t.extractfile("tcc-%s/COPYING" % TCC_VERSION)
        with open(os.path.join(dest, "COPYING"), "wb") as o:
            o.write(f.read())
    with open(os.path.join(dest, "README.txt"), "w", newline="\n") as o:
        o.write("TinyCC %s (https://bellard.org/tcc/), GNU LGPL 2.1 (COPYING).\n"
                "WideMarks runs it at the first start to compile the game code on this computer.\n"
                "The complete source of these binaries is in source/tcc-%s.tar.bz2 (also at %s).\n"
                % (TCC_VERSION, TCC_VERSION, TCC_SOURCE))


def realesrgan(platform, tools):
    data = get(ESRGAN % ESRGAN_PLATFORM[platform])
    dest = os.path.join(tools, "realesrgan")
    os.makedirs(os.path.join(dest, "models"), exist_ok=True)
    exe = "realesrgan-ncnn-vulkan" + (".exe" if platform == "windows" else "")
    wanted = {exe: exe}
    if platform == "windows":
        wanted["vcomp140.dll"] = "vcomp140.dll"                      # OpenMP runtime the Windows build needs
    for m in ESRGAN_MODELS:
        wanted["models/" + m] = "models/" + m
    found = set()
    with zipfile.ZipFile(io.BytesIO(data)) as z:
        for n in z.namelist():
            parts = n.split("/")                                     # the archive may or may not have a top folder
            for i in range(len(parts)):
                key = "/".join(parts[i:])
                if key in wanted and key not in found:
                    with open(os.path.join(dest, wanted[key]), "wb") as f:
                        f.write(z.read(n))
                    found.add(key)
                    break
    missing = sorted(set(wanted) - found)
    if missing:
        sys.exit("realesrgan archive: missing " + ", ".join(missing))
    if platform != "windows":
        make_exec(os.path.join(dest, exe))
    for rel, url in LICENCES.items():
        with open(os.path.join(tools, rel), "wb") as f:
            f.write(get(url))
    with open(os.path.join(dest, "README.txt"), "w", newline="\n") as o:
        o.write("Real-ESRGAN ncnn Vulkan 0.2.5.0 (https://github.com/xinntao/Real-ESRGAN), BSD 3-Clause.\n"
                "WideMarks runs it at the first start to enlarge the track pictures of your copy of Skidmarks.\n"
                "It needs a graphics card with Vulkan; without one the game uses the original pictures.\n"
                "Models: realesr-animevideov3-x4 and realesrgan-x4plus (Real-ESRGAN, BSD 3-Clause).\n")


def main():
    if len(sys.argv) != 3 or sys.argv[1] not in ESRGAN_PLATFORM:
        sys.exit("usage: fetch_tools.py <windows|linux|macos> <out folder>")
    platform, out = sys.argv[1], os.path.abspath(sys.argv[2])
    tools = os.path.join(out, "tools")
    shutil.rmtree(tools, ignore_errors=True)
    os.makedirs(tools)
    if platform != "macos":
        source = get(TCC_SOURCE)
        if platform == "windows":
            tcc_windows(tools, source)
        else:
            tcc_linux(tools, os.path.join(out, ".work"))
            with tarfile.open(fileobj=io.BytesIO(source), mode="r:bz2") as t:   # COPYING (LGPL 2.1) from the official source
                with open(os.path.join(tools, "tcc", "COPYING"), "wb") as o:
                    o.write(t.extractfile("tcc-%s/COPYING" % TCC_VERSION).read())
            shutil.rmtree(os.path.join(out, ".work"), ignore_errors=True)
    realesrgan(platform, tools)
    print("tools ready in", tools)


if __name__ == "__main__":
    main()
