#!/usr/bin/env bash
# Linux/macOS/Git Bash 或 ESP-IDF 终端中的构建脚本。
set -euo pipefail
ROLE="${1:-main}"
FRESH="${2:-}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="$ROOT/build-$ROLE"

if [[ "$FRESH" == "--fresh" ]]; then
  rm -rf "$BUILD"
fi

idf.py -B "$BUILD" \
  -DSDKCONFIG="$BUILD/sdkconfig" \
  -DSDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.$ROLE.defaults" \
  -DIDF_TARGET=esp32s3 \
  -DCMAKE_MAKE_PROGRAM="$(command -v ninja)" \
  build
