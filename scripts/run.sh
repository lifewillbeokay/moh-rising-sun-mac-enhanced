#!/bin/bash
# Reuse the paths verified during the local build.
set -euo pipefail
cd "$(dirname "$0")/.."
exec python3 - <<'PY'
import json
import os
from pathlib import Path

binary = Path(".build/Rising Sun Classic.app/Contents/MacOS/RisingSun").resolve()
paths = Path(".build/discs.json")
if not binary.is_file() or not paths.is_file():
    raise SystemExit("First run ./scripts/build.sh with your disc images.")
os.execv(binary, [str(binary), *json.loads(paths.read_text())])
PY
