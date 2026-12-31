# CPhrase

Assembles recorded segments into a sung phrase for OpenUtau’s WORLDLINE-R and R1.1 renderers. It ports the phrase logic in `Worldline.cs` from C# to C++ and uses CWorldline for synthesis. The gain, direct-phoneme and envelope operations also draw on `Renderers.cs`, `WorldlineRenderer.cs` and `ResamplerItem.cs`.
The tension of R1.1 uses the glottal model of [COuGlottal](../COuGlottal/README.md), and `PhraseBlend` ports the cross-synthesis in `CrossSynthDSP.cs`.

Create a phrase with `PhraseCreate`. If the segment timings are known, call `PhraseReserve` with the latest segment end in milliseconds to avoid reallocations.
For each segment, find its source range with `PhraseFindRange`,
analyze it with `PhraseAnalyze`, then crossfade it into the phrase with `PhraseAdd`. Analysis can be reused for the same source and range.
For R1.1, `PhraseAnalyzeWithRd` also returns the glottal shape as one double per frame. Cache it with the analysis
and pass it to `PhraseAddWithRd` or `PhraseSetNoteWithRd` to avoid fitting it again when editing a note.
Set the pitch and any optional expression curves before calling `PhraseSynthesize`. For a single CLASSIC note, use `PhraseSetNote` on an empty phrase.
To move between voice colours (OpenUtau's XSY), synthesize the phrase once with each and pass both to `PhraseBlend`.

See the [C header](include/cphrase.h) for buffer sizes and a call sequence, or the [wasm example](../../wasm/test-phrase.mjs).
