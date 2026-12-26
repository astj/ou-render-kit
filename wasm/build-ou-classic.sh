#!/bin/bash
# Builds wasm/ou-classic.wasm with Zig 0.17.1, for example from `pip install ziglang==0.17.1`:
#   ZIG="python3 -m ziglang" wasm/build-ou-classic.sh
set -euo pipefail
cd "$(dirname "$0")/.."
zig=${ZIG:-zig}

exports=(malloc free)
for header in OpenUtau/COuWavtool/include/*.h Hifisampler/COuHifisampler/include/*.h; do
    exports+=($(grep -oE '\bOu[A-Za-z0-9]+\(' "$header" | tr -d '(' | sort -u))
done
$zig c++ --target=wasm32-wasi -std=c++17 -O3 -DNDEBUG -fno-exceptions -fno-rtti -mexec-model=reactor -s \
    OpenUtau/COuWavtool/*.cpp Hifisampler/COuHifisampler/*.cpp -ISources/Shared -IOpenUtau/COuWavtool/include -IHifisampler/COuHifisampler/include -o wasm/ou-classic.wasm "${exports[@]/#/-Wl,--export=}"
chmod 644 wasm/ou-classic.wasm
ls -l wasm/ou-classic.wasm
