# CWorldline

Estimates pitch and analyzes and synthesizes voiced audio using OpenUtau’s worldline engine. The C++ implementation comes from OpenUtau’s `cpp/worldline`, with a public C header and local adaptations. It uses WORLD for speech processing and libpyin for pYIN pitch estimation.

Use `F0FrameCount` to size the pitch track and `F0` to fill it. Initialize an analysis configuration with
`InitAnalysisConfig`, then pass the audio and pitch to `WorldAnalysisF0In`. For synthesis, allocate
`WorldSynthesisSampleCount` samples and call `WorldSynthesis`.

The [C header](include/cworldline.h) lists the native API. The [wasm comparison](../../wasm/compare.mjs) shows the analysis and synthesis calls exported by ou-render.wasm.
