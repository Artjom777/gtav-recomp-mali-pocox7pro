#!/bin/bash
# Cross-compile the ReXGlue SDK (runtime libraries) for Android arm64-v8a with the NDK.
# Usage: tools/android/build_sdk.sh [configure|build|install|all]   (default: all)
set -e
source ~/android-tools/env.sh
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
SDK=$ROOT/rexglue-sdk
# GTAV_ARM64_MARCH: -march for the SDK; GTAV_SDK_SUFFIX: a separate build/install folder for
# another target (the POCO X7 Pro ARMv9.2-A APK uses -v9 and armv9.2-a; the default is the
# ARMv8.2-A baseline shared by the POCO X7 and every other phone).
MARCH=${GTAV_ARM64_MARCH:-armv8.2-a+lse+rcpc+dotprod}
SUFFIX=${GTAV_SDK_SUFFIX:-}
BUILD=$SDK/out/build/android-arm64$SUFFIX
PREFIX=$SDK/out/install/android-arm64$SUFFIX
JOBS=${JOBS:-4}
step=${1:-all}
if [ "$step" = configure ] || [ "$step" = all ]; then
  cmake -S "$SDK" -B "$BUILD" -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
    -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-30 -DANDROID_STL=c++_shared \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_STANDARD=23 \
    -DCMAKE_C_FLAGS="-march=$MARCH" -DCMAKE_CXX_FLAGS="-march=$MARCH -fno-semantic-interposition" \
    -DCMAKE_SHARED_LINKER_FLAGS="-Wl,-Bsymbolic-functions" \
    -DCMAKE_INSTALL_PREFIX="$PREFIX" \
    -DREXGLUE_ENABLE_TRACY=OFF -DREXGLUE_BUILD_TESTS=OFF \
    -DSDL_X11=OFF -DSDL_WAYLAND=OFF
fi
if [ "$step" = build ] || [ "$step" = all ]; then
  cmake --build "$BUILD" -j"$JOBS"
fi
if [ "$step" = install ] || [ "$step" = all ]; then
  cmake --install "$BUILD"
  # The install registers its prefix in ~/.cmake/packages; a host configure must never find it.
  grep -l "android-arm64" ~/.cmake/packages/rexglue/* 2>/dev/null | xargs -r -I{} mv {} "$BUILD/registry-entry"
fi
