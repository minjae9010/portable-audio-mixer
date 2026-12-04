#!/usr/bin/env bash
# LLVM-MinGW UCRT cross-build using the same CMake targets as the native build.
set -euo pipefail
: "${LLVM_MINGW_ROOT:?Set LLVM_MINGW_ROOT to the extracted LLVM-MinGW directory}"
project_root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
toolchain_root="$(cd -- "$LLVM_MINGW_ROOT" && pwd)"
build_root="$project_root/build-cross"
tool_prefix="$toolchain_root/bin/x86_64-w64-mingw32"
exe_suffix=
if [[ -f "$tool_prefix-clang++.exe" ]]; then exe_suffix=.exe; fi
cmake -S "$project_root" -B "$build_root" -G Ninja \
  -DCMAKE_SYSTEM_NAME=Windows -DCMAKE_SYSTEM_PROCESSOR=x86_64 -DCMAKE_BUILD_TYPE=Release \
  "-DCMAKE_CXX_COMPILER=$tool_prefix-clang++$exe_suffix" \
  "-DCMAKE_RC_COMPILER=$tool_prefix-windres$exe_suffix"
cmake --build "$build_root" --parallel
printf 'Built Windows x64 GUI: %s\n' "$build_root/PortableMixer.exe"
printf 'Built Windows test binaries (run CTest on Windows): %s\n' "$build_root"
