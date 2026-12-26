# COuWavtool

Joins resampled notes into a phrase using the simple, convergence or coalesce wavtool from OpenUtau’s CLASSIC renderer. The wavtools are C++ ports of the C# implementations. The zero-phase peak filter in `phase.cpp` is derived from NWaves.

Create the wavtool with `OuWavtoolCreate`. Quantize each resampled note once
with `OuQuantize` and pass the notes in order to `OuWavtoolAdd`. After the last note, call `OuWavtoolFinish`
and read the mono 44.1 kHz phrase from `OuWavtoolSamples` before freeing the wavtool.

See the [C header](include/ou_wavtool.h) for note and envelope fields, or the [wasm example](../../wasm/test.mjs).
