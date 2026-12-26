# CSeparation

Prepares audio for hnsep and reconstructs the harmonic signal from the model’s mask. This is a C++ port of the signal processing in OpenUtau’s `Analysis/Hnsep.cs`, used by WORLDLINE-R1.1 and Hifisampler.

Pass mono 44.1 kHz audio to `SeparationCreate`. For each piece, run hnsep on `SeparationSpectrum` and pass its
output to `SeparationApplyMask` before moving to the next piece. Read the harmonic signal with `SeparationHarmonic`;
subtract it from the input to recover the noise. The caller supplies the model and inference runtime.

See the [C header](include/cseparation.h) for tensor layout and lifetimes, or the [wasm example](../../wasm/test-separation.mjs).
