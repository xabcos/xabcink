#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
mkdir -p out
chmod 700 out
clang++ -std=c++17 -O2 -framework CoreText -framework CoreGraphics -framework CoreFoundation tools/glyphs.mm -o out/glyphs
clang++ -O2 -std=c++17 tools/landscape.cpp -o out/landscape
out/landscape > out/landscape.h
python3 tools/books.py
python3 tools/books.py --system
if test $# -gt 0;then python3 tools/books.py "$@";fi
