#!/bin/bash
# Input is a local code map, never used as a boot executable.
set -euo pipefail
cd "$(dirname "$0")/.."
core="$PWD/.build/deps/ModernGekko/vendor/dolphin"
out="$PWD/.build/translation"
gen="$out/generated"
if [[ ! -f "$gen/generated.h" || ! -f "$gen/main.dol" ]] || ! cmp -s .build/translate.dol "$gen/main.dol" || [[ ! -f "$gen/generated_smc.txt" ]]; then
    DOLRECOMP_C_CHUNK_INSTRUCTIONS=1024 DOLRECOMP_DISPATCH_LOOKUP=indexed \
         .build/host/vendor/dolphin/DolRecomp/dolrecomp --cpu gekko --gamecube -j4 .build/translate.dol "$out"
    cp .build/translate.dol "$gen/main.dol"
    touch "$gen/generated_smc.txt"
fi
CMAKE_NINJA_FORCE_RESPONSE_FILE=1 cmake -S "$core/module-template" -B .build/module -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_DEPLOYMENT_TARGET=14.0 -DGAME_ID=GR8E69 \
    -DGENERATED_DIR="$gen" -DRECOMPCORE_MODULE_ENABLE_IPO=OFF -DRECOMPCORE_MODULE_OPT_LEVEL=1
cmake --build .build/module -j "${JOBS:-5}"
