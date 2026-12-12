# Third-party software and content

WideMarks is GPL-3.0-or-later (see `LICENSE`). The release packages also contain the programs below, unchanged,
each under its own licence. Their licence texts are in the package next to them.

| Component | Version | Where in the package | Licence | Used for |
|---|---|---|---|---|
| [TinyCC](https://bellard.org/tcc/) | 0.9.27 | `tools/tcc` (Windows, Linux) | GNU LGPL 2.1 (`tools/tcc/COPYING`) | compiles the game code at the first start |
| [Real-ESRGAN ncnn Vulkan](https://github.com/xinntao/Real-ESRGAN) | 0.2.5.0 | `tools/realesrgan` | BSD 3-Clause (`tools/realesrgan/LICENSE-*.txt`) | enlarges the track pictures at the first start |
| [ncnn](https://github.com/Tencent/ncnn) (inside Real-ESRGAN ncnn Vulkan) | 20220420 | `tools/realesrgan` | BSD 3-Clause | |
| Real-ESRGAN models `realesr-animevideov3-x4`, `realesrgan-x4plus` | 0.2.5.0 | `tools/realesrgan/models` | BSD 3-Clause | |
| Microsoft OpenMP runtime `vcomp140.dll` (Windows) | 14 | `tools/realesrgan` | Visual C++ redistributable | needed by the Windows build of Real-ESRGAN |
| [SDL2](https://www.libsdl.org/) | 2.x | linked into `widemarks` (Windows); system library (Linux, macOS) | zlib | window, sound, controllers |
| [Moira](https://github.com/dirkwhoffmann/Moira) by Dirk W. Hoffmann | | source in `common/core/ext/moira` (with its `LICENSE`); developer tools only, not in the packages | MIT | reference 68000 interpreter |
| [libchdr](https://github.com/rtissera/libchdr) by Romain Tisserand | 0.3.0 (commit 47d7941) | linked into `widemarks`; source in `common/ext/libchdr` | BSD 3-Clause (notice below) | reads CHD images of your CD at the first start |
| LZMA SDK (inside libchdr) by Igor Pavlov | 26.02 | linked into `widemarks` | public domain | CHD decompression |
| [miniz](https://github.com/richgel999/miniz) (inside libchdr) | 3.1.2 | linked into `widemarks` | MIT (notice below) | CHD decompression |
| [Zstandard](https://github.com/facebook/zstd) decoder (inside libchdr) | 1.5.7 | linked into `widemarks` | BSD 3-Clause (notice below) | CHD decompression |
| [dr_flac](https://github.com/mackron/dr_libs) (inside libchdr) by David Reid | 0.13.4 | linked into `widemarks` | public domain or MIT-0 | CHD decompression (CD audio) |

TinyCC is LGPL: the complete source of the shipped binaries is in the package, in `tools/tcc/source`. Windows: the
official win64 binaries of 0.9.27, with the official source archive `tcc-0.9.27.tar.bz2` (also at
<https://download.savannah.gnu.org/releases/tinycc/>). Linux: the binaries of the Ubuntu `tcc` package (0.9.27 built
from the plain archive crashes on current systems), with the complete Ubuntu source package of that version and its
`copyright` file (`copyright-debian.txt`). Both are fetched by the release workflow (`scripts/fetch_tools.py`).

The compiler is run as a separate program: WideMarks does not link TinyCC. The modules it makes from your copies of
the games (`skidcode` and `ussmcode`, `.dll` / `.so` / `.dylib`) stay on your computer.

## The original games

Skidmarks, Super Skidmarks and Ultimate Super Skidmarks are (c) Acid Software (Ultimate Super Skidmarks published by
Guildhall). WideMarks contains none of their files: no code, graphics, sounds, music, tracks, texts or data. At the
first start you point the program to your own copy (Skidmarks: WHDLoad `data` folder or the five ADF images;
Ultimate Super Skidmarks: an image of the CD, its `SuperSkidmarks+` folder or the WHDLoad data folder); everything
the game needs is made from it on your computer, in `games/<game>/` (`gamedata/`, the game code module) and
`games/shared/tracks` (the remastered tracks). An optional Kickstart ROM is only read for its topaz 8 font
(`games/<game>/topaz8.bin`). Do not share these files.

The car models of SUPER HI-RES in `assets/skidmarks/cars` and `assets/ussm/cars` are pixel art redrawn for this
project from the original car pictures (cleaner tones, glass, tyres, rims, lights; the tilted pictures through 3D
proxies of the cars). They are the only part of WideMarks drawn from the original games; they will be removed from
the repository and the packages, and offered separately, if the rights holders ask for it.

## Notices of the libraries linked into WideMarks

### libchdr

```
Copyright Romain Tisserand
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:
    * Redistributions of source code must retain the above copyright
      notice, this list of conditions and the following disclaimer.
    * Redistributions in binary form must reproduce the above copyright
      notice, this list of conditions and the following disclaimer in the
      documentation and/or other materials provided with the distribution.
    * Neither the name of the <organization> nor the
      names of its contributors may be used to endorse or promote products
      derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL <COPYRIGHT HOLDER> BE LIABLE FOR ANY
DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

### Zstandard

```
BSD License

For Zstandard software

Copyright (c) Meta Platforms, Inc. and affiliates. All rights reserved.

Redistribution and use in source and binary forms, with or without modification,
are permitted provided that the following conditions are met:

 * Redistributions of source code must retain the above copyright notice, this
   list of conditions and the following disclaimer.

 * Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimer in the documentation
   and/or other materials provided with the distribution.

 * Neither the name Facebook, nor Meta, nor the names of its contributors may
   be used to endorse or promote products derived from this software without
   specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR
ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

### miniz

```
Copyright 2013-2014 RAD Game Tools and Valve Software
Copyright 2010-2014 Rich Geldreich and Tenacious Software LLC
All Rights Reserved.

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
```
