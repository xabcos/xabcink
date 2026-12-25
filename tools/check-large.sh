#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
source tools/native.sh
umask 077
clang++ "${flags[@]}" "${core[@]}" src/inbox.cpp tests/large.cpp -lz -o out/test-large
python3 tests/large.py
