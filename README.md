# ou-render-kit

An unofficial Swift package and a WebAssembly module for parts of [OpenUtau](https://github.com/openutau/OpenUtau)'s singing synthesis pipeline.

## Targets

Each target listed below is available as a SwiftPM library product with a C API.

| Target | OpenUtau feature | Source | Licenses |
| --- | --- | --- | --- |
| [CWorldline](OpenUtau/CWorldline/README.md) | Pitch estimation, WORLD analysis and synthesis | Imported C++ with local changes | MIT, WORLD and libpyin notices |
| [CPhrase](OpenUtau/CPhrase/README.md) | WORLDLINE-R / R1.1 phrase assembly and rendering, voice colour blending | C++ port of C# | MIT, BSD-3-Clause, plus CWorldline dependencies |
| [CSeparation](OpenUtau/CSeparation/README.md) | Harmonic separation with hnsep for WORLDLINE-R1.1 and Hifisampler | C++ port of C# | MIT, WORLD notices |
| [COuWavtool](OpenUtau/COuWavtool/README.md) | CLASSIC wavtools (simple, convergence, coalesce) | C++ port of C# | MIT |
| [COuHifisampler](Hifisampler/COuHifisampler/README.md) | CLASSIC Hifisampler processing around the vocoder | C++ port of OpenUtau's Hifisampler | Apache-2.0, MIT, ISC, BSD-3-Clause |

These targets are internal, without a library product. SwiftPM builds them along with the targets that need them.

| Target | Used by | Source | Licenses |
| --- | --- | --- | --- |
| [COuGlottal](OpenUtau/COuGlottal/README.md) | CPhrase and COuHifisampler, for tension | C++ port of C# | MIT, BSD-3-Clause |
| CWorld | CWorldline, CSeparation and CPhrase | Vendored [WORLD](Vendor/WORLD) | WORLD notices |
| CPyin | CWorldline | Vendored [libpyin](Vendor/libpyin) | libpyin notices |

[ou-render.wasm](wasm/ou-render.wasm) exposes these five targets through one instance and one linear memory. Applications supply the neural models and run inference.

## Licenses

Original code outside `Hifisampler/` is [MIT licensed](LICENSE). Project contributions under `Hifisampler/`, including its tests and fixtures, use [Apache-2.0](Hifisampler/LICENSE). See [third-party notices](THIRD_PARTY_NOTICES.md) for upstream licenses and the files to include when distributing each build. For `ou-render.wasm`, that is [ou-render.LICENSES.txt](wasm/ou-render.LICENSES.txt) alone.

For build and test instructions, see [Development](DEVELOPMENT.md).
