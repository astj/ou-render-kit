# COuHifisampler

Renders a CLASSIC note around an external neural vocoder. This C++ code ports OpenUtau’s C# Hifisampler, itself a port of openhachimi/hifisampler (Apache-2.0). The mel processing also draws on SingingVocoders and librosa, and tension uses the glottal model of [COuGlottal](../../OpenUtau/COuGlottal/README.md), which draws on ciglet. See the [component notices](../../THIRD_PARTY_NOTICES.md) for attribution.

Initialize a note with `OuHifisamplerNoteInit`. If `OuHifisamplerNeedsHarmonic` requests a harmonic signal,
supply one using hnsep (see [CSeparation](../../OpenUtau/CSeparation/README.md)). Call `OuHifisamplerCreate`, then run
pc-nsf-hifigan on each piece's mel spectrogram and F0. Return each waveform with `OuHifisamplerAddWaveform`.
Call `OuHifisamplerFinish` and read the note from `OuHifisamplerSamples` before freeing the sampler.

Long notes can be split for inference, and the input may be a slice of the recording. Note-level gender, tension,
breathiness and voicing add to their curves. `loop` and `amplitudeModulation` are the `e` and `A` flags. Unlike OpenUtau's,
the port limits tension's harmonic amplitude interpolation to within one bin of the loudest bin, and produces repeatable noise
for a given seed.

See the [C header](include/ou_hifisampler.h) for note fields and vocoder dimensions, or the [wasm example](../../wasm/test.mjs).
