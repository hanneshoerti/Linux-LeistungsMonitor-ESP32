#!/usr/bin/env bash
# Baut dist/Leistungsmonitor-x86_64.AppImage.
# Benötigt: cargo, pip-Pakete cargo-zigbuild und ziglang, curl, squashfs-tools
set -euo pipefail
cd "$(dirname "$0")/.."
TOOLS=.tools; mkdir -p "$TOOLS" dist build
fetch() { [ -s "$TOOLS/$1" ] || curl -fsSL --retry 3 -o "$TOOLS/$1" "$2"; }
fetch runtime-x86_64 https://github.com/AppImage/type2-runtime/releases/download/continuous/runtime-x86_64
fetch appimagetool https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-x86_64.AppImage
chmod +x "$TOOLS/appimagetool"

# Gegen eine alte glibc gebaut, damit eine Datei auf Ubuntu ab 20.04 und CachyOS läuft
TARGET=x86_64-unknown-linux-gnu
(cd pc-app && cargo zigbuild --locked --release --target "$TARGET.2.31")
BIN=$(find pc-app/target/$TARGET/release -maxdepth 1 -type f -name leistungsmonitor)

DIR=build/AppDir; rm -rf "$DIR"; mkdir -p "$DIR/usr/bin"
install -m755 "$BIN" "$DIR/usr/bin/leistungsmonitor"
ln -s usr/bin/leistungsmonitor "$DIR/AppRun"
cp pc-app/assets/leistungsmonitor.desktop pc-app/assets/leistungsmonitor.png "$DIR/"
cp pc-app/assets/leistungsmonitor.png "$DIR/.DirIcon"
ARCH=x86_64 "$TOOLS/appimagetool" --appimage-extract-and-run --no-appstream \
  --runtime-file "$TOOLS/runtime-x86_64" "$DIR" dist/Leistungsmonitor-x86_64.AppImage
ls -lh dist
