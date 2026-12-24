#!/bin/bash
# Paths on the command line are relative to the caller's directory.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
if [[ "$(uname -sm)" != "Darwin arm64" ]]; then
    echo "This build requires an Apple silicon Mac and a native arm64 shell." >&2
    exit 1
fi
for tool in git cmake ninja python3 xcrun; do
    command -v "$tool" >/dev/null || { echo "Missing $tool" >&2; exit 1; }
done
python3 "$here/prepare.py" "$@"
"$here/bootstrap.sh"
"$here/host.sh"
"$here/module.sh"
"$here/package.sh"
