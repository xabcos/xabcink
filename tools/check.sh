#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
source tools/native.sh
clang++ "${flags[@]}" "${core[@]}" tests/read.cpp -lz -o out/check
clang++ "${flags[@]}" "${core[@]}" tests/import.cpp -lz -o out/import
clang++ "${flags[@]}" "${core[@]}" src/history.cpp tests/spine.cpp -lz -o out/spine
clang++ "${flags[@]}" tests/panel.cpp -o out/panel
out/panel
tools/transfer-check.sh
out/check out/sample.xb preview
python3 tests/import_test.py
if test $# -gt 0; then
  out/check out/private.xb
  python3 tests/import_test.py "$@"
fi
swiftc -O tests/browser.swift -o out/browser
out/browser
if test $# -gt 0;then out/browser private;fi
