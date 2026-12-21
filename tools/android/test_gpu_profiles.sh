#!/bin/bash
# Host build and run of the GPU/device profile tests (POCO X7 Pro, POCO X7, Mali, Adreno).
# No Android SDK or Vulkan needed: g++ builds gtav/src/native/gpu_profile.cpp with the test.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
OUT=$ROOT/build/android/gpu_profile_test
mkdir -p "$(dirname "$OUT")"
g++ -std=c++20 -O2 -Wall -Wextra -Werror \
  -I"$ROOT/gtav/src/native" \
  "$ROOT/gtav/src/native/gpu_profile.cpp" \
  "$ROOT/tools/android/gpu_profile_test.cpp" \
  -o "$OUT"
"$OUT"
