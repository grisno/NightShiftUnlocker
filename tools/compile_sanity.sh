#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
CXX="${CXX:-clang++}"

"$CXX" \
  -std=c++14 \
  -Wall -Wextra -Wpedantic -Werror \
  -DMODULE_VERSION=2.2.4 \
  -DPRODUCT_NAME=NightShiftUnlocker \
  -I"$ROOT/tools/compile_stubs" \
  -fsyntax-only \
  "$ROOT/NightShiftUnlocker/kern_start.cpp"

echo "[PASS] clang++ C++14 syntax/regression check"
