#!/bin/bash
# Fetch the Mesa PanVK custom Vulkan driver for the POCO X7 (Mali-G615 MC2, kbase CSF v11).
# It is an optional build input: the APK build packs it as libvulkan_panfrost.so and uses it only
# on the POCO X7 (GameActivity + GTAV_VULKAN_LOADER); POCO X7 Pro and other phones keep their
# system Vulkan driver.
# Output: build/android/panvk/{libvulkan_panfrost.so,meta.json} (not committed; Mesa is MIT).
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
OUT=${1:-$ROOT/build/android/panvk}
VER=26.3.0-panvk.8
TAG="Mesa.$VER"
URL="https://github.com/MineGraph-bilibili/panvk-Android/releases/download/$TAG/Mesa.$VER.zip"
SHA256=e71e23cdd2ddf52f72d7c348b5754df323cd56fbe6e0087b4c5c9b116565be4b

mkdir -p "$OUT"
if [ -f "$OUT/libvulkan_panfrost.so" ] && [ -f "$OUT/meta.json" ] &&
   echo "$SHA256  $OUT/panvk.zip" | sha256sum -c --status 2>/dev/null; then
  echo "panvk: already fetched in $OUT"
  exit 0
fi
echo "panvk: downloading $VER"
curl -fsSL -o "$OUT/panvk.zip" "$URL"
echo "$SHA256  $OUT/panvk.zip" | sha256sum -c -
unzip -o -q "$OUT/panvk.zip" libvulkan_panfrost.so meta.json -d "$OUT"
rm -f "$OUT/panvk.zip"
[ -s "$OUT/libvulkan_panfrost.so" ] || { echo "panvk: libvulkan_panfrost.so missing" >&2; exit 1; }
echo "panvk: $OUT/libvulkan_panfrost.so ($(du -h "$OUT/libvulkan_panfrost.so" | cut -f1))"
