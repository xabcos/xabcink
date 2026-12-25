#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
source tools/native.sh
umask 077
if ! test -f out/probe.epub || ! test -f out/companion.epub || ! test -f out/too-many.epub; then python3 tests/probe.py;fi
clang++ "${flags[@]}" tests/access.cpp -o out/access-check
out/access-check
clang -std=c99 -O2 -c main/qr/qrcodegen.c -o out/qrcodegen.o
clang++ "${flags[@]}" "${core[@]}" src/inbox.cpp tests/transfer.cpp out/qrcodegen.o -lz -o out/transfer
clang++ "${flags[@]}" "${core[@]}" src/history.cpp tests/cache.cpp -lz -o out/cache-check
python3 - <<'PYTHON'
import tempfile,subprocess
with tempfile.TemporaryDirectory(dir='out') as root:
    subprocess.run(['out/transfer',root],check=True)
with tempfile.TemporaryDirectory(dir='out') as root:
    subprocess.run(['out/cache-check',root],check=True)
PYTHON
for name in join allow browse manage confirm empty;do
    sips -s format png out/"$name".pbm --out out/"$name".png >/dev/null
done
swiftc -O tests/scan.swift -o out/scan
out/scan
swiftc -O tests/send.swift -o out/send
out/send --phone
out/send
