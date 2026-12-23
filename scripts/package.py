#!/usr/bin/env python3
# WideMarks: makes the release zip of one platform.
#
#   python scripts/package.py <windows|linux|macos> <build folder> <tools folder> <out folder> [version]
#
# <tools folder> is the output of fetch_tools.py (it contains tools/). The zip holds only what this project made or
# may redistribute: the launcher/game, wmbuild, our own remastered car sheets, the third-party tools with their
# licences and the documents. No file of Skidmarks and nothing made from it: the player's own copy is turned into
# the game at the first start, on the player's computer.
# SPDX-License-Identifier: GPL-3.0-or-later
import os
import re
import shutil
import stat
import sys
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DOCS = ["README.md", "LICENSE", "CHANGELOG.md", "THIRD_PARTY.md", "recomplauncher.json"]
# never in a package, whatever ends up in the folders (a last line of defence)
FORBIDDEN = re.compile(r"(\.adf|\.ipf|\.hdf|\.rom|\.chd|\.iso|\.cue|\.key|(skid|ussm)code\.(dll|so|dylib)|install\.ini|topaz8\.bin|gamedata|/gen/|(skid|ussm)_\d+\.c|(skid|ussm)_table\.c)$|/gamedata/|/build/|/games/",
                       re.IGNORECASE)


def version():
    m = re.search(r"project\(WideMarks VERSION ([0-9.]+)", open(os.path.join(ROOT, "CMakeLists.txt")).read())
    if not m:
        sys.exit("cannot read the version from CMakeLists.txt")
    return m.group(1)


def main():
    if len(sys.argv) not in (5, 6) or sys.argv[1] not in ("windows", "linux", "macos"):
        sys.exit("usage: package.py <windows|linux|macos> <build folder> <tools folder> <out folder> [version]")
    platform, build, tools, out = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4]
    ver = sys.argv[5] if len(sys.argv) == 6 and sys.argv[5] else version()
    ext = ".exe" if platform == "windows" else ""
    stage = os.path.join(out, "widemarks")
    shutil.rmtree(stage, ignore_errors=True)
    os.makedirs(stage)

    for exe in ("widemarks", "wmbuild"):
        src = os.path.join(build, exe + ext)
        if not os.path.isfile(src):
            sys.exit(src + " not found: build the Release configuration first")
        shutil.copy2(src, os.path.join(stage, exe + ext))
    for d in DOCS:
        shutil.copy2(os.path.join(ROOT, d), stage)
    shutil.copytree(os.path.join(ROOT, "games", "skidmarks", "assets"), os.path.join(stage, "assets", "skidmarks"))
    shutil.copytree(os.path.join(ROOT, "games", "ussm", "assets"), os.path.join(stage, "assets", "ussm"))
    if os.path.isdir(os.path.join(tools, "tools")):
        shutil.copytree(os.path.join(tools, "tools"), os.path.join(stage, "tools"))
    else:
        print("warning: no third-party tools in", tools, "(the package will need a system compiler)")

    name = "widemarks-%s-%s.zip" % (ver, {"windows": "windows-x64", "linux": "linux-x64", "macos": "macos"}[platform])
    zpath = os.path.join(out, name)
    if os.path.exists(zpath):
        os.remove(zpath)
    count = 0
    with zipfile.ZipFile(zpath, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for dirpath, dirs, files in os.walk(stage):
            dirs.sort()
            for f in sorted(files):
                full = os.path.join(dirpath, f)
                arc = os.path.relpath(full, out).replace(os.sep, "/")
                if FORBIDDEN.search("/" + arc):
                    sys.exit("refusing to package " + arc)
                info = zipfile.ZipInfo.from_file(full, arc)
                runs = f in ("widemarks", "wmbuild", "tcc", "realesrgan-ncnn-vulkan") or f.endswith(".exe")
                info.external_attr = (stat.S_IFREG | (0o755 if runs else 0o644)) << 16
                info.compress_type = zipfile.ZIP_DEFLATED
                with open(full, "rb") as fh:
                    z.writestr(info, fh.read())
                count += 1
    print("created %s (%d files)" % (zpath, count))


if __name__ == "__main__":
    main()
