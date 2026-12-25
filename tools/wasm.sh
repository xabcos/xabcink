#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
# Apple Clang only ships the WebAssembly backend in some toolchain versions.
compiler=${WASM_CXX:-clang++}
if [[ -z ${WASM_CXX:-} ]] && ! "$compiler" --print-targets | grep -q wasm32; then
  if command -v brew >/dev/null; then
    compiler="$(brew --prefix llvm)/bin/clang++"
  fi
fi
if ! "$compiler" --print-targets 2>/dev/null | grep -q wasm32; then
  echo 'Use a compiler with wasm32 support. Install Homebrew llvm or set WASM_CXX.' >&2
  exit 1
fi
for unit in reader web;do
  "$compiler" -std=c++17 -target wasm32-unknown-unknown -ffreestanding -fno-builtin -fno-exceptions -fno-rtti -nostdlib -Isrc -Iout -O3 -c "src/$unit.cpp" -o "out/$unit.wasm.o"
done
"$(rustc --print sysroot)/lib/rustlib/aarch64-apple-darwin/bin/rust-lld" -flavor wasm --no-entry --export=__heap_base --export=xb_preview_remove --export=xb_load --export=xb_action --export=xb_value --export=xb_draw --export=xb_state --export=xb_state_size --export=xb_restore out/{reader,web}.wasm.o -o out/reader.wasm
