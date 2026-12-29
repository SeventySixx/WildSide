# Licences

Code by others, or kept as a separate library, that is part of this repository or of the program.

## Screen filters: `libs/retrofx`

MIT, copyright (c) 2026 SeventySixx (full text below; also in `libs/retrofx/LICENSE`). Some of its filters are ports of
others' work:

| Filter | From | Licence |
|---|---|---|
| Sharp bilinear | Themaister, via libretro slang-shaders | public domain |
| Handheld LCD (lcd3x) | Gigaherz, via libretro slang-shaders | public domain |
| CRT | Timothy Lottes, via libretro slang-shaders | public domain |
| Smooth edges (the AdvMAME2x rule) | written for retrofx | MIT |
| Smooth edges (xBR level 4, four passes) | Hyllian, via libretro slang-shaders, ported to HLSL | MIT, copyright (C) 2011-2015 Hyllian |
| Composite video, phosphor persistence, scanlines, CRT mask, chromatic aberration, curved screen | written for retrofx | MIT |
| Rewind picture (video tape wound back) | written for retrofx | MIT |

## Rewind: `libs/rewindfx`

MIT, copyright (c) 2026 SeventySixx (full text below; also in `libs/rewindfx/LICENSE`).

### MIT licence (retrofx and rewindfx)

```
MIT License

Copyright (c) 2026 SeventySixx

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## FM synthesis: `third_party/ymfm`

ymfm by Aaron Giles, BSD 3-Clause:

```
BSD 3-Clause License

Copyright (c) 2021, Aaron Giles
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this
   list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimer in the documentation
   and/or other materials provided with the distribution.

3. Neither the name of the copyright holder nor the names of its
   contributors may be used to endorse or promote products derived from
   this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

## SDL

The game is linked with [SDL 3](https://libsdl.org), zlib licence; it is not included in this repository.

## Installer and release package

- libarchive (BSD 2-clause), zlib (zlib), bzip2 (BSD-style) and liblzma of XZ Utils (0BSD), linked into
  `wildside-setup`; fetched at fixed versions by `cmake/archive.cmake`.
- CPython (PSF licence), shipped in `python/` to run the converter: the official embeddable package on Windows, the
  [python-build-standalone](https://github.com/astral-sh/python-build-standalone) build on Linux, which also links in
  bzip2, expat, libedit, libffi, liblzma, libuuid, mpdecimal, ncurses, OpenSSL 3, zlib and zlib-ng, each under its own
  licence (texts in `packaging/linux/licenses/`, in the package's `licenses/` folder).

## Linux packages

- The programs contain libstdc++ and libgcc of GCC (GPL 3 with the GCC Runtime Library Exception).
- The AppImage starts with [type2-runtime](https://github.com/AppImage/type2-runtime) (MIT), which contains squashfuse
  (BSD 2-clause) and libfuse (LGPL 2.1).
