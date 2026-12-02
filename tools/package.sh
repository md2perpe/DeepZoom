#!/usr/bin/env bash
# Deep Zoom - packs the macOS (or Linux) download: DeepZoom-<platform>.zip with a
# DeepZoom folder holding the deepzoom binary, the example paths and the README.
# Copyright (c) 2026 Tiny Moosh Games Inc. All rights reserved.
#
#   tools/package.sh [build-dir] [out-dir] [platform-name]
#   e.g. tools/package.sh build dist macos-arm64
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
cd "$root"

build="${1:-build}"
out="${2:-dist}"
case "$(uname -s)-$(uname -m)" in
    Darwin-arm64)  default_name=macos-arm64 ;;
    Darwin-x86_64) default_name=macos-x64 ;;
    Linux-*)       default_name=linux-$(uname -m) ;;
    *)             default_name=$(uname -s | tr '[:upper:]' '[:lower:]') ;;
esac
name="${3:-$default_name}"

bin="$build/bin/deepzoom"
[ -x "$bin" ] || { echo "Not built yet: $bin is missing. Build with: cmake --build $build" >&2; exit 1; }

stage="$out/DeepZoom"
zip="$out/DeepZoom-$name.zip"
rm -rf "$stage" "$zip"
mkdir -p "$stage/paths"
cp "$bin" "$stage/"
cp README.md "$stage/"
cp paths/*.dzpath "$stage/paths/"

# Apple Silicon refuses to run unsigned code; an ad-hoc signature is enough
# for a binary that is built and run by the same person (it is not notarised).
if [ "$(uname -s)" = Darwin ]; then
    codesign --force --sign - "$stage/deepzoom"
fi

(cd "$out" && rm -f "DeepZoom-$name.zip" && zip -qr "DeepZoom-$name.zip" DeepZoom)
echo "Packed $zip ($(du -h "$zip" | cut -f1)):"
(cd "$out" && find DeepZoom -type f -exec ls -l {} \; | awk '{printf "  %-40s %10d bytes\n", $9, $5}')
