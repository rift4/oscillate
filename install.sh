#!/usr/bin/env bash
#
# install.sh — build Oscillate and install it as a desktop application.
#
#   1. creates ~/.local/bin (if missing)
#   2. moves the built binary there as `oscillate`
#   3. writes ~/.local/share/applications/Oscillate.desktop
#   4. copies the icon to ~/.local/share/oscillate/app/oscillate.png
#   5. the .desktop file points Exec at the binary and Icon at the PNG
#
set -euo pipefail

REPO_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="$REPO_DIR/build"
BINARY="$BUILD_DIR/oscillate"

BIN_DIR="$HOME/.local/bin"
BIN_DST="$BIN_DIR/oscillate"

APP_DIR="$HOME/.local/share/applications"
DESKTOP="$APP_DIR/Oscillate.desktop"

ICON_SRC="$REPO_DIR/assets/oscillate.png"
ICON_DIR="$HOME/.local/share/oscillate/app"
ICON_DST="$ICON_DIR/oscillate.png"

if [ ! -f "$ICON_SRC" ]; then
    echo "error: icon not found at $ICON_SRC" >&2
    exit 1
fi

# --- build if the binary isn't there yet -----------------------------------
if [ ! -x "$BINARY" ]; then
    echo "==> building oscillate"
    cmake -S "$REPO_DIR" -B "$BUILD_DIR" -DCMAKE_BUILD_TYPE=Release
    cmake --build "$BUILD_DIR" -j"$(nproc 2>/dev/null || echo 4)"
fi

if [ ! -x "$BINARY" ]; then
    echo "error: built binary not found at $BINARY" >&2
    exit 1
fi

# --- 1. ~/.local/bin --------------------------------------------------------
echo "==> ensuring $BIN_DIR exists"
mkdir -p "$BIN_DIR"

# --- 2. move the binary ----------------------------------------------------
echo "==> installing binary to $BIN_DST"
mv -f "$BINARY" "$BIN_DST"
chmod +x "$BIN_DST"

# --- 4. install the icon (256x256 PNG) -------------------------------------
echo "==> installing icon to $ICON_DST"
mkdir -p "$ICON_DIR"
cp -f "$ICON_SRC" "$ICON_DST"

# --- 3. desktop entry ------------------------------------------------------
echo "==> writing $DESKTOP"
mkdir -p "$APP_DIR"
cat > "$DESKTOP" <<EOF
[Desktop Entry]
Type=Application
Version=1.0
Name=Oscillate
GenericName=Oscilloscope
Comment=Oscilloscope visualiser for system audio
Exec=$BIN_DST
Icon=$ICON_DST
Terminal=false
Categories=AudioVideo;Audio;Utility;
StartupNotify=true
StartupWMClass=oscillate
EOF

chmod 644 "$DESKTOP"

# --- refresh the desktop database (best effort) ----------------------------
if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database "$APP_DIR" >/dev/null 2>&1 || true
fi

echo
echo "Installed:"
echo "  binary : $BIN_DST"
echo "  desktop: $DESKTOP"
echo "  icon   : $ICON_DST"
echo
echo "Launch with: oscillate   (or find 'Oscillate' in your app launcher)"
