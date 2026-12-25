#!/bin/bash
# With no arguments, compare the original sample stories and leave private files untouched.
set -euo pipefail
cd "$(dirname "$0")/.."
if [[ $# == 0 ]]; then exec python3 tests/fixtures.py; fi
source tools/native.sh
clang++ "${flags[@]}" "${core[@]}" tests/frames.cpp -lz -o out/frames
out/frames "$1" | node tests/parity.js "${2:-out/private.xb}"
clang++ "${flags[@]}" "${core[@]}" tests/cadence.cpp -lz -o out/cadence
out/cadence "$1"
clang++ "${flags[@]}" "${core[@]}" src/history.cpp tests/cache.cpp -lz -o out/cache-check
python3 - "$1" <<'PYTHON'
import subprocess, sys, tempfile
with tempfile.TemporaryDirectory(dir='out') as folder:
    subprocess.run(['out/cache-check', folder, sys.argv[1]],check=True)
PYTHON
