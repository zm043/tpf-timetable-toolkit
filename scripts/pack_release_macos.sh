#!/usr/bin/env bash
set -euo pipefail

# Build and package TPF Timetable Toolkit for macOS.
# Usage (from repository root on macOS):
#   bash scripts/pack_release_macos.sh [QT_PREFIX_PATH]
# Example:
#   bash scripts/pack_release_macos.sh "$HOME/Qt/6.8.0/macos"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
QT_PREFIX="${1:-${QT_PREFIX_PATH:-}}"
BASE_URL="${BASE_URL:-https://dl.6352653.xyz}"

VERSION="$(sed -nE 's/.*project\s*\(\s*tpf_timetable_toolkit\s+VERSION\s+([0-9]+\.[0-9]+(\.[0-9]+)?).*/\1/p' "$ROOT_DIR/CMakeLists.txt" | head -n 1)"
if [[ -z "$VERSION" ]]; then
    echo "Failed to detect version from CMakeLists.txt" >&2
    exit 1
fi

ARCH="$(uname -m)"
BUILD_DIR="$ROOT_DIR/build_macos"
OUT_DIR="$ROOT_DIR/release_out"
mkdir -p "$OUT_DIR"

CMAKE_ARGS=(-B "$BUILD_DIR" -S "$ROOT_DIR" -DCMAKE_BUILD_TYPE=Release)
if [[ -n "$QT_PREFIX" ]]; then
    CMAKE_ARGS+=(-DCMAKE_PREFIX_PATH="$QT_PREFIX")
fi

echo "[1/3] Configuring & building v$VERSION ($ARCH)..."
cmake "${CMAKE_ARGS[@]}"
cmake --build "$BUILD_DIR" --target tpf_timetable_toolkit -j"$(sysctl -n hw.ncpu)"

APP_BUNDLE="$BUILD_DIR/tpf_timetable_toolkit.app"
if [[ ! -d "$APP_BUNDLE" ]]; then
    echo "Expected app bundle not found at $APP_BUNDLE" >&2
    exit 1
fi

MACDEPLOYQT="macdeployqt"
if [[ -n "$QT_PREFIX" && -x "$QT_PREFIX/bin/macdeployqt" ]]; then
    MACDEPLOYQT="$QT_PREFIX/bin/macdeployqt"
fi

echo "[2/3] Running $MACDEPLOYQT..."
"$MACDEPLOYQT" "$APP_BUNDLE" -always-overwrite

ZIP_NAME="tpft-${VERSION}-macos-${ARCH}.zip"
ZIP_PATH="$OUT_DIR/$ZIP_NAME"
rm -f "$ZIP_PATH"

echo "[3/3] Compressing $ZIP_NAME..."
ditto -c -k --sequesterRsrc --keepParent "$APP_BUNDLE" "$ZIP_PATH"

SHA256="$(shasum -a 256 "$ZIP_PATH" | awk '{print $1}')"
SIZE_BYTES="$(stat -f%z "$ZIP_PATH")"

echo ""
echo "Done!"
echo "  Version : $VERSION"
echo "  ZIP     : $ZIP_PATH"
echo "  SHA-256 : $SHA256"
echo "  Size    : $SIZE_BYTES bytes"
echo ""
echo "Add this block into latest.json:"
cat <<EOF
  "macos": {
    "url": "${BASE_URL%/}/$ZIP_NAME",
    "sha256": "$SHA256",
    "size": $SIZE_BYTES
  }
EOF
