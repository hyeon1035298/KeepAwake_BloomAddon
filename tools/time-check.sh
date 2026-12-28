#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
#
# Builds tools/time-check.cpp, the checks of the times the window and the tray show
# (mod/awake_time.h), and runs it. No window, no Explorer. OUT_DIR (default build/time-check).
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
cxx="${CXX:-/c/Program Files/Windhawk/Compiler/bin/clang++.exe}"
out="${OUT_DIR:-$root/build/time-check}"
mkdir -p "$out"

"$cxx" -target x86_64-w64-mingw32 -O2 -DUNICODE -D_UNICODE -DNOMINMAX -std=c++23 -Wall -Wextra \
    -Wno-missing-field-initializers -static -s "$root/tools/time-check.cpp" -o "$out/time-check.exe"
"$out/time-check.exe"
