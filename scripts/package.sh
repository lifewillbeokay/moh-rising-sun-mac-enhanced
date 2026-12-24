#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
app="$PWD/.build/Rising Sun Classic.app"
contents="$app/Contents"
module=gGR8E69_recomp.dylib
# A newer SDK advertises pipe2 even for releases where it cannot be called.
# A weak import here crashed libusb before the first video frame on macOS 26.
imports="$(nm -um .build/host/classic/RisingSun)"
if grep -q ' _pipe2 ' <<<"$imports"; then
    echo "Unsupported pipe2 import. Reconfigure with ./scripts/host.sh." >&2
    exit 1
fi
mkdir -p "$contents"/{MacOS,Frameworks,Resources}
cp apple/Info.plist "$contents/"
cp .build/host/classic/RisingSun "$contents/MacOS/"
cp ".build/module/$module" "$contents/Frameworks/"
ditto .build/deps/ModernGekko/vendor/dolphin/Data/Sys "$contents/Resources/Sys"
codesign --force --sign - "$contents/Frameworks/$module"
codesign --force --sign - "$app"
codesign --verify --deep --strict "$app"
echo "Built $app"
