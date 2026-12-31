# Third-party notices

Original ou-render-kit code outside `Hifisampler/`, including `Sources/Shared` and the build scripts, is covered by the root [MIT license](LICENSE).
Project contributions under `Hifisampler/`, including the Swift tests and JSON fixtures in `Hifisampler/Tests/`, are distributed under [Apache-2.0](Hifisampler/LICENSE).
The components below retain their upstream licenses and notices.

Except for the Zig runtime, everything below comes from OpenUtau commit `0fe7964` or is used as that commit references it.
Sections give a revision of their own only where OpenUtau pins one.

Include this notice and the root license when distributing builds. For a build containing
`COuHifisampler`, also include the full [Apache License 2.0](Hifisampler/LICENSE).
Distribute the bundled `wasm/ou-render.wasm` with [ou-render.LICENSES.txt](wasm/ou-render.LICENSES.txt) instead, which has everything it needs in one file.
`wasm/build-licenses.mjs` makes that file from the sections below, and adds the full text of each file they link to.

Apps show these sections to people who only have the app. What is about the source code goes under "In this repository" at the
end of a section, which they can leave out.

| SwiftPM product | Third-party components used |
| --- | --- |
| CWorldline | OpenUtau, WORLD (including Ooura FFT), libpyin and its bundled libgvps |
| CPhrase | OpenUtau, ciglet and the dependencies of CWorldline |
| CSeparation | OpenUtau, vocal-remover and WORLD (including Ooura FFT) |
| COuWavtool | OpenUtau and NWaves |
| COuHifisampler | OpenUtau, hifisampler, SingingVocoders, librosa and ciglet |

## OpenUtau

<https://github.com/openutau/OpenUtau>, commit `0fe7964`

The engine is made of its `worldline` library, with changes, and of C++ ports of other parts: the phrase synthesis of its
WORLDLINE renderers, the wavtools of its CLASSIC renderer, its glottal model, its Hifisampler resampler, and what it computes
before and after the hnsep network.

```
The MIT License (MIT)

Copyright (c) 2014 StAkira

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

### In this repository

- `OpenUtau/CWorldline` is `cpp/worldline` of OpenUtau.
- `OpenUtau/CSeparation` is a C++ port of `OpenUtau.Core/Analysis/Hnsep.cs`, without what runs the network.
- `OpenUtau/CPhrase` is a C++ port of the phrase synthesis in `OpenUtau.Core/Render/Worldline.cs`, and of
  `ApplyDynamics` in `OpenUtau.Core/Render/Renderers.cs`, `AddDirects` in `OpenUtau.Core/Classic/WorldlineRenderer.cs`,
  `ApplyEnvelope` in `OpenUtau.Core/Classic/ResamplerItem.cs` and `StftBlend` in `OpenUtau.Core/SignalChain/CrossSynthDSP.cs`.
- `OpenUtau/COuGlottal` is a C++ port of `GlottalRd.cs` and `LfModel.cs` in `OpenUtau.Core/Analysis`.
- `OpenUtau/COuWavtool` ports the wavtools of OpenUtau's CLASSIC renderer.
- `Hifisampler/COuHifisampler` ports its Hifisampler resampler.

Local changes in `OpenUtau/CWorldline`:

- The third-party `spline.h` is not used. `worldline/common/natural_spline.{h,cpp}` is an independent replacement.
- Synthesis shares the unit gains of neutral tension frames and applies the low-frequency aperiodicity floor without a full matrix copy.
- R1.1 shares the periodic zero row, copies only shifted harmonic rows, and rebuilds noise targets by frame for level matching.
- Debug-only code that writes `.npy` files is removed, as are the unused audio output, tests and build files.
- `include/cworldline.h` is a plain C header added for Swift.
- The pYIN estimator skips inputs too short for a pitch track and releases the track from libpyin with `free`.
- `pyin.h` is included without an `extern "C"` block around it, since the header now has its own.

## WORLD

<https://github.com/mmorise/World>, commit `f8dd5fb`, with OpenUtau's `world.patch` applied

It analyzes and synthesizes voices, with small changes.

```
/* ----------------------------------------------------------------- */
/*           WORLD: High-quality speech analysis,                    */
/*           manipulation and synthesis system                       */
/*           developed by M. Morise                                  */
/*           http://www.kisc.meiji.ac.jp/~mmorise/world/english/     */
/* ----------------------------------------------------------------- */
/*                                                                   */
/*  Copyright (c) 2010  M. Morise                                    */
/*                                                                   */
/* All rights reserved.                                              */
/*                                                                   */
/* Redistribution and use in source and binary forms, with or        */
/* without modification, are permitted provided that the following   */
/* conditions are met:                                               */
/*                                                                   */
/* - Redistributions of source code must retain the above copyright  */
/*   notice, this list of conditions and the following disclaimer.   */
/* - Redistributions in binary form must reproduce the above         */
/*   copyright notice, this list of conditions and the following     */
/*   disclaimer in the documentation and/or other materials provided */
/*   with the distribution.                                          */
/* - Neither the name of the M. Morise nor the names of its          */
/*   contributors may be used to endorse or promote products derived */
/*   from this software without specific prior written permission.   */
/*                                                                   */
/* THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND            */
/* CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES,       */
/* INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF          */
/* MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE          */
/* DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS */
/* BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,          */
/* EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED   */
/* TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,     */
/* DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON */
/* ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,   */
/* OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY    */
/* OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE           */
/* POSSIBILITY OF SUCH DAMAGE.                                       */
/* ----------------------------------------------------------------- */
```

### Ooura FFT

WORLD combines FFT routines by Takuya Ooura with wrappers by M. Morise.
Copyright Takuya OOURA, 1996-2001. Ooura permits use, copying, modification and distribution for any
purpose, including commercial use, without fee, and asks that modifications reference the
[original FFT package](https://www.kurims.kyoto-u.ac.jp/~ooura/fft.html).

### WORLD macro definitions

They carry this separate notice.

```
Copyright (c) 2008-2011 The Department of Arts and Culture,
The Government of the Republic of South Africa.

Contributors:  Meraka Institute, CSIR, South Africa.
               Giulio Paci.

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to
deal in the Software without restriction, including without limitation the
rights to use, copy, modify, merge, publish, distribute, sublicense, and/or
sell copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:
The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS
IN THE SOFTWARE.

MODIFIED: Giulio Paci
DATE    : 22 January 2016
```

### In this repository

`Vendor/WORLD`, with the FFT in `fft.cpp` and the macro definitions in `include/world/macrodefinitions.h`. Local changes:

- The state of `randn()` is `thread_local`, so that phrases can be rendered in parallel.
- `GetNoiseSpectrum()` in `synthesis.cpp` never writes more than `fft_size` values. The sound is the same where it did not
  before.

## libpyin

<https://github.com/Sleepwalking/libpyin>, commit `b381353`, with OpenUtau's `libpyin.patch` applied

It estimates pitch.

```
Copyright (c) 2015-2017, Kanru Hua
All rights reserved.

Redistribution and use in source and binary forms, with or without modification,
are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this
list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright notice,
this list of conditions and the following disclaimer in the documentation and/or
other materials provided with the distribution.

3. Neither the name of the copyright holder nor the names of its contributors
may be used to endorse or promote products derived from this software without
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

### In this repository

`Vendor/libpyin`. Local changes: `pyin.h` defaults `FP_TYPE` to `double` and declares C linkage for C++.
`yin.c` computes squared differences for multiple lags together. The test program and its `external` folder are left out.

## libgvps

<https://github.com/Sleepwalking/libgvps>, commit `2f1b410`

It finds the best path through the pitch candidates of libpyin.

```
Copyright (c) 2015, Kanru Hua
All rights reserved.

Redistribution and use in source and binary forms, with or without modification,
are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this
list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright notice,
this list of conditions and the following disclaimer in the documentation and/or
other materials provided with the distribution.

3. Neither the name of the copyright holder nor the names of its contributors
may be used to endorse or promote products derived from this software without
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

### In this repository

`Vendor/libpyin/libgvps`, without local changes.

## NWaves

<https://github.com/ar1st0crat/NWaves>, version 0.9.6 (commit `fa3e07e`), the NuGet package OpenUtau depends on

The zero-phase peak filter of the wavtools is based on NWaves, rewritten in C++.

```
MIT License

Copyright (c) 2017 Tim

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

### In this repository

`OpenUtau/COuWavtool/phase.cpp`.

## vocal-remover

<https://github.com/yxlllc/vocal-remover>, derived from <https://github.com/tsurumeso/vocal-remover>

The hnsep network, which separates voice and noise, comes from it. What is computed before and after the network is ported to
C++ from OpenUtau, which names it as the source.

```
MIT License

Copyright (c) 2019 tsurumeso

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

### In this repository

`OpenUtau/CSeparation`, a port of OpenUtau's `Hnsep.cs`. The network itself is not here.

## hifisampler

<https://github.com/openhachimi/hifisampler>

OpenUtau's Hifisampler is a port of it, and the one here is a port of that. It is under the
[Apache License 2.0](Hifisampler/LICENSE).

Changes: it was translated from Python to C# for OpenUtau, and from there to C++. The neural networks run outside of it, it
can work on a part of a recording, and it splits long notes.

### In this repository

`Hifisampler/COuHifisampler`. The files that come from it say what was changed in each. The neural networks it is used with
are not here.

## SingingVocoders

<https://github.com/openvpi/SingingVocoders>

The mel spectrogram of Hifisampler is from there, by way of hifisampler and OpenUtau, and
translated to C++.

```
MIT License

Copyright (c) 2023 Team OpenVPI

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

### In this repository

`Hifisampler/COuHifisampler/mel.cpp`.

## librosa

<https://github.com/librosa/librosa>

The mel bands of Hifisampler follow it, rewritten in C++.

```
Copyright (c) 2013--2026, librosa development team.

Permission to use, copy, modify, and/or distribute this software for any
purpose with or without fee is hereby granted, provided that the above
copyright notice and this permission notice appear in all copies.

THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
```

### In this repository

`Hifisampler/COuHifisampler/mel.cpp`.

## ciglet

<https://github.com/Sleepwalking/ciglet>

The model of the glottal source is ported from it, by way of OpenUtau, and
translated to C++.

```
Copyright (c) 2016-2019, Kanru Hua
All rights reserved.

Redistribution and use in source and binary forms, with or without modification,
are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this
list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright notice,
this list of conditions and the following disclaimer in the documentation and/or
other materials provided with the distribution.

3. Neither the name of the copyright holder nor the names of its contributors
may be used to endorse or promote products derived from this software without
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

### In this repository

`OpenUtau/COuGlottal`.

## Zig runtime in ou-render.wasm

`wasm/ou-render.wasm` includes parts of the runtime libraries shipped with Zig 0.17.1, unchanged:

- Zig's own runtime code, under the [MIT License of Zig](wasm/licenses/zig.txt).
- [musl](wasm/licenses/musl.txt) and [cloudlibc](wasm/licenses/cloudlibc.txt), as parts of wasi-libc.
- The C++ libraries of LLVM and the rest of wasi-libc. They need no notice here, since the LLVM exception to Apache-2.0
  covers code that is embedded by compiling.
