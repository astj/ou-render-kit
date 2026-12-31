#!/bin/bash
# Builds wasm/ou-render.wasm with the version of Zig in wasm/requirements.txt. See DEVELOPMENT.md for how to install it.
set -euo pipefail
cd "$(dirname "$0")/.."
zig=${ZIG:-zig}
expected=$(sed -nE 's/^ziglang==([0-9]+\.[0-9]+\.[0-9]+).*/\1/p' wasm/requirements.txt)
actual=$($zig version)
if [[ $actual != "$expected" ]]; then
    echo "Zig $expected is needed, but this is $actual" >&2
    exit 1
fi
objects=$(mktemp -d)
trap 'rm -rf "$objects"' EXIT

flags="--target=wasm32-wasi -O3 -DNDEBUG -DFP_TYPE=double"
folders=(Vendor/WORLD Vendor/libpyin OpenUtau/CWorldline OpenUtau/COuGlottal OpenUtau/CSeparation OpenUtau/CPhrase)
for folder in "${folders[@]}"; do flags+=" -I$folder/include -I$folder"; done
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
find "${folders[@]}" -name '*.c' -o -name '*.cpp' | sort | xargs -P 4 -I{} bash -c 'set -euo pipefail; compile {}'

classic=(OpenUtau/COuWavtool Hifisampler/COuHifisampler)
for folder in "${classic[@]}"; do
    for src in "$folder"/*.cpp; do
        $zig c++ --target=wasm32-wasi -std=c++17 -O3 -DNDEBUG -fno-exceptions -fno-rtti \
            -ISources/Shared -IOpenUtau/COuGlottal/include -I"$folder/include" -c "$src" -o "$objects/${src//\//_}.o"
    done
done

exports=(F0FrameCount F0 InitAnalysisConfig WorldAnalysisF0In WorldSynthesisSampleCount WorldSynthesis
    SeparationCreate SeparationPieceCount SeparationFrameCount SeparationSpectrum SeparationApplyMask SeparationHarmonic SeparationFree
    PhraseFindRange PhraseAnalysisSize PhraseAnalyze PhraseCreate PhraseReserve PhraseAdd PhraseSetNote PhraseSetPitch PhraseSetCurves PhraseFrameCount
    PhraseAnalyzeWithRd PhraseAddWithRd PhraseSetNoteWithRd
    PhraseF0 PhraseSampleCount PhraseSynthesize PhraseFree PhraseApplyGains PhraseApplyDirect PhraseBlend
    malloc free)
for folder in "${classic[@]}"; do
    for header in "$folder"/include/*.h; do
        exports+=($(grep -oE '\bOu[A-Za-z0-9]+\(' "$header" | tr -d '(' | sort -u))
    done
done
$zig c++ --target=wasm32-wasi -O3 -mexec-model=reactor -s "$objects"/*.o -o wasm/ou-render.wasm "${exports[@]/#/-Wl,--export=}"
chmod 644 wasm/ou-render.wasm
node wasm/build-licenses.mjs
ls -l wasm/ou-render.wasm
