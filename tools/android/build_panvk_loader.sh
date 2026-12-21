#!/bin/bash
# Build a private Khronos Vulkan loader for Android arm64-v8a. The system libvulkan.so on Android
# only loads the vendor ICD; this loader reads VK_DRIVER_FILES, so the game can load the Mesa PanVK
# custom driver (libvulkan_panfrost.so) from the APK without root or replacing system files.
# The normal Android build uses the phone's system Vulkan loader.
# Output: build/android/panvk/libvulkan_panvk_loader.so
# Needs: Android NDK, cmake >= 3.22, ninja, network (first run clones Vulkan-Headers + Vulkan-Loader).
#   tools/android/build_panvk_loader.sh [JOBS]
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
if [ -f "$HOME/android-tools/env.sh" ]; then
  # shellcheck disable=SC1090
  source "$HOME/android-tools/env.sh"
fi
: "${ANDROID_NDK_HOME:?set ANDROID_NDK_HOME (Android NDK r27+) or create ~/android-tools/env.sh}"
TAG=vulkan-sdk-1.4.341.0
OUT=${PANVK_OUT:-$ROOT/build/android/panvk}
W=${PANVK_LOADER_WORK:-$ROOT/build/android/panvk_loader}
JOBS=${1:-4}
SRC_HEADERS=$W/Vulkan-Headers
SRC_LOADER=$W/Vulkan-Loader
PREFIX=$W/headers-install

mkdir -p "$OUT" "$W"
if [ -f "$OUT/libvulkan_panvk_loader.so" ]; then
  echo "panvk loader: already built in $OUT"
  exit 0
fi

if [ ! -d "$SRC_HEADERS/.git" ]; then
  rm -rf "$SRC_HEADERS"
  git clone --depth 1 --branch "$TAG" https://github.com/KhronosGroup/Vulkan-Headers.git "$SRC_HEADERS"
fi
if [ ! -d "$SRC_LOADER/.git" ]; then
  rm -rf "$SRC_LOADER"
  git clone --depth 1 --branch "$TAG" https://github.com/KhronosGroup/Vulkan-Loader.git "$SRC_LOADER"
fi
# Upstream CMake refuses Android; the loader itself already has Android WSI code (see the patch).
if ! grep -q 'VK_USE_PLATFORM_ANDROID_KHR' "$SRC_LOADER/CMakeLists.txt"; then
  git -C "$SRC_LOADER" apply "$ROOT/tools/android/patches/vulkan-loader-android.patch"
fi

cmake -S "$SRC_HEADERS" -B "$W/headers-build" -G Ninja \
  -DCMAKE_INSTALL_PREFIX="$PREFIX" -DCMAKE_BUILD_TYPE=Release
cmake --build "$W/headers-build" --target install

cmake -S "$SRC_LOADER" -B "$W/loader-build" -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-30 -DANDROID_STL=c++_static \
  -DCMAKE_BUILD_TYPE=Release \
  -DVULKAN_HEADERS_INSTALL_DIR="$PREFIX" \
  -DBUILD_TESTS=OFF \
  -DBUILD_WSI_XCB_SUPPORT=OFF -DBUILD_WSI_XLIB_SUPPORT=OFF -DBUILD_WSI_XLIB_XRANDR_SUPPORT=OFF \
  -DBUILD_WSI_WAYLAND_SUPPORT=OFF -DBUILD_WSI_DIRECTFB_SUPPORT=OFF \
  -DCMAKE_SHARED_LINKER_FLAGS="-Wl,-soname,libvulkan_panvk_loader.so"
cmake --build "$W/loader-build" -j"$JOBS" --target vulkan

cp "$W/loader-build/loader/libvulkan.so" "$OUT/libvulkan_panvk_loader.so"
"$ANDROID_NDK_HOME/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-strip" --strip-debug \
  "$OUT/libvulkan_panvk_loader.so"
echo "panvk loader: $OUT/libvulkan_panvk_loader.so ($(du -h "$OUT/libvulkan_panvk_loader.so" | cut -f1))"
