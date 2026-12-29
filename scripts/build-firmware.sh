#!/usr/bin/env bash
# Baut dist/leistungsmonitor-komplett.bin (erstes Flashen per USB) und
# dist/leistungsmonitor-update.bin (Update über die Weboberfläche).
# Lädt arduino-cli, ESP32-Core und Bibliotheken nach .tools/arduino.
set -euo pipefail
cd "$(dirname "$0")/.."
ROOT=$PWD; A=$ROOT/.tools/arduino; LIBS=$A/user/libraries
CORE=3.3.13
mkdir -p "$LIBS" dist build
get() { # Ziel, URL
  [ -d "$1" ] && return
  rm -rf "$1.tmp"; mkdir -p "$1.tmp"
  curl -fsSL --retry 3 "$2" | tar xz -C "$1.tmp" "${@:3}"
  mv "$1.tmp" "$1"
}
GH=https://github.com
get "$A/cli" $GH/arduino/arduino-cli/releases/download/v1.3.1/arduino-cli_1.3.1_Linux_64bit.tar.gz
get "$LIBS/lvgl" $GH/lvgl/lvgl/archive/refs/tags/v8.4.0.tar.gz --strip 1
get "$LIBS/GFX_Library_for_Arduino-1.7.0" $GH/moononournation/Arduino_GFX/archive/refs/tags/v1.7.0.tar.gz --strip 1
get "$LIBS/ArduinoJson" $GH/bblanchon/ArduinoJson/archive/refs/tags/v7.4.2.tar.gz --strip 1

# Nur die Werkzeuge für den ESP32-S3 laden, das spart mehrere Gigabyte
if [ ! -f "$A/package_esp32s3_index.json" ]; then
  curl -fsSL --retry 3 -o "$A/index.json" $GH/espressif/arduino-esp32/releases/download/$CORE/package_esp32_index.json
  python3 - "$A" $CORE <<'PY'
import json, sys
root, version = sys.argv[1:]
index = json.load(open(f"{root}/index.json"))
package = index["packages"][0]
core = next(p for p in package["platforms"] if p["version"] == version)
keep = {"esp-x32", "esptool_py", "esp32s3-libs", "mklittlefs"}
core["toolsDependencies"] = [t for t in core["toolsDependencies"] if t["name"] in keep]
wanted = {(t["name"], t["version"]) for t in core["toolsDependencies"]}
package["platforms"] = [core]
package["tools"] = [t for t in package["tools"] if (t["name"], t["version"]) in wanted]
json.dump(index, open(f"{root}/package_esp32s3_index.json", "w"))
PY
fi
cat > "$A/cli.yaml" <<YAML
board_manager: {additional_urls: ["file://$A/package_esp32s3_index.json"]}
directories: {data: "$A/data", downloads: "$A/downloads", user: "$A/user"}
network: {connection_timeout: 600s}
YAML
CLI=("$A/cli/arduino-cli" --config-file "$A/cli.yaml")
# Fehlende allgemeine Arduino-Indizes sind hier unwichtig, geprüft wird der Core selbst
[ -d "$A/data/packages/esp32/hardware/esp32/$CORE" ] || "${CLI[@]}" core install "esp32:esp32@$CORE" || true
[ -d "$A/data/packages/esp32/hardware/esp32/$CORE" ] || { echo "ESP32-Core fehlt" >&2; exit 1; }

# ctags erzeugt sonst Funktionsprototypen. Der Sketch braucht keine, daher genügt ein Platzhalter
mkdir -p "$A/ctags"; printf '#!/bin/sh\nexit 0\n' > "$A/ctags/ctags"; chmod +x "$A/ctags/ctags"

FQBN=esp32:esp32:esp32s3:FlashSize=16M,PSRAM=opi,PartitionScheme=app3M_fat9M_16MB,CDCOnBoot=cdc,USBMode=hwcdc
FLAGS="-DLV_CONF_INCLUDE_SIMPLE -I$ROOT/firmware/leistungsmonitor"
"${CLI[@]}" compile --fqbn "$FQBN" --warnings default --output-dir build/firmware \
  --build-property "runtime.tools.ctags.path=$A/ctags" \
  --build-property "compiler.c.extra_flags=$FLAGS" --build-property "compiler.cpp.extra_flags=$FLAGS" \
  firmware/leistungsmonitor
cp build/firmware/leistungsmonitor.ino.bin dist/leistungsmonitor-update.bin
cp build/firmware/leistungsmonitor.ino.merged.bin dist/leistungsmonitor-komplett.bin
ls -lh dist
