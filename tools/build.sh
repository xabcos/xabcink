#!/bin/bash
# Native macOS build. Optional arguments are local, private EPUB file paths.
set -euo pipefail
umask 077
cd "$(dirname "$0")/.."
mkdir -p out
chmod 700 out
host=false
if [[ ${1:-} == --host ]]; then host=true; shift; fi
if [[ $(uname -sm) != 'Darwin arm64' ]]; then
  echo 'The font generator and WebKit tests require native Apple Silicon macOS.' >&2
  exit 1
fi
if [[ $# -ne 0 && $# -ne 3 ]]; then
  echo 'Usage: tools/build.sh [--host] [first.epub second.epub third.epub]' >&2
  exit 2
fi
if [[ -n ${PYTHONOPTIMIZE:-} ]]; then
  echo 'Unset PYTHONOPTIMIZE so that release checks run.' >&2
  exit 2
fi
export PYTHONDONTWRITEBYTECODE=1
if "$host"; then python3 tools/fetch.py --host; else python3 tools/fetch.py; fi
tools/assets.sh "$@"
tools/wasm.sh
if [[ $# -gt 0 ]]; then python3 tools/preview.py --private; else python3 tools/preview.py; fi
if ! "$host"; then tools/firmware.sh; fi
tools/check.sh "$@"
