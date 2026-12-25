#!/bin/bash
set -euo pipefail
# Use the physical path so that DWARF prefix maps agree with Clang/GCC on symlinked workspaces.
cd -P "$(dirname "$0")/.."
if [[ "${XABC_TEST:-OFF}" == ON ]]; then python3 tests/probe.py; fi
sdk="$PWD/out/sdk"
if [[ -z ${IDF_PATH:-} && -d "$sdk/native" ]]; then
  source "$sdk/native/bin/activate"
  export IDF_PATH="$sdk/idf" IDF_TOOLS_PATH="$sdk" IDF_PYTHON_ENV_PATH="$sdk/native"
  if [[ -d "$sdk/roms" ]]; then export ESP_ROM_ELF_DIR="$sdk/roms"; fi
  export PATH="$sdk/xtensa-esp-elf/bin:$PATH"
fi
: "${IDF_PATH:?First source the ESP-IDF v5.4.3 export.sh script. See docs/build.md.}"
export IDF_COMPONENT_MANAGER=0 IDF_SKIP_CHECK_SUBMODULES=1
cmake -S "$PWD" -B "$PWD/out/firmware" -G Ninja -DIDF_TARGET=esp32s3 \
  -DXABC_TEST="${XABC_TEST:-OFF}" -DPYTHON="$(command -v python3)" \
  -DPYTHON_DEPS_CHECKED=1 -DSDKCONFIG="$PWD/out/sdkconfig"
cmake --build out/firmware --parallel 6
