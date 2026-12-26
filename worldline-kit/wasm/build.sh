#!/bin/bash
# Builds wasm/worldline.wasm with Zig 0.17.1, for example from `pip install ziglang==0.17.1`:
#   ZIG="python3 -m ziglang" wasm/build.sh
set -euo pipefail
cd "$(dirname "$0")/.."
zig=${ZIG:-zig}
objects=$(mktemp -d)
trap 'rm -rf "$objects"' EXIT

flags="--target=wasm32-wasi -O3 -DNDEBUG -DFP_TYPE=double"
for folder in CWorld CPyin CWorldline CSeparation CPhrase; do flags+=" -ISources/$folder/include -ISources/$folder"; done
flags+=" -ISources/Shared"
export zig objects flags
compile() {
    case $1 in
        *.c) language=(cc) ;;
        *) language=(c++ -std=c++17 -fno-exceptions) ;;
    esac
    $zig "${language[@]}" $flags -c "$1" -o "$objects/$(tr / _ <<< "$1").o"
}
export -f compile
find Sources -name '*.c' -o -name '*.cpp' | sort | xargs -P 4 -I{} bash -c 'set -euo pipefail; compile {}'

exports=(F0FrameCount F0 InitAnalysisConfig WorldAnalysisF0In WorldSynthesisSampleCount WorldSynthesis
    SeparationCreate SeparationPieceCount SeparationFrameCount SeparationSpectrum SeparationApplyMask SeparationHarmonic SeparationFree
    PhraseFindRange PhraseAnalysisSize PhraseAnalyze PhraseCreate PhraseAdd PhraseSetNote PhraseSetPitch PhraseSetCurves PhraseFrameCount
    PhraseF0 PhraseSampleCount PhraseSynthesize PhraseFree PhraseApplyGains PhraseApplyDirect
    malloc free)
$zig c++ --target=wasm32-wasi -O3 -mexec-model=reactor -s "$objects"/*.o -o wasm/worldline.wasm "${exports[@]/#/-Wl,--export=}"
chmod 644 wasm/worldline.wasm
ls -l wasm/worldline.wasm
