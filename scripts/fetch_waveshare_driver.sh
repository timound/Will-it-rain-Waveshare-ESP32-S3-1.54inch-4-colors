#!/usr/bin/env bash
# Copies the Waveshare e-paper driver files (Apache-2.0) into the sketch folder.
# The driver is not redistributed in this repository.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SKETCH="$ROOT/WeatherMascots"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

git clone --depth 1 https://github.com/waveshareteam/ESP32-S3-ePaper-1.54G.git "$TMP/repo"
SRC="$TMP/repo/Example/Arduino_3.2.0/examples/08_E_paper_test"

if [ ! -d "$SRC" ]; then
  echo "Example folder not found: $SRC" >&2
  echo "The Waveshare repository layout may have changed; copy the driver files by hand (see README)." >&2
  exit 1
fi

# every file of the example except its .ino
find "$SRC" -maxdepth 1 -type f ! -name '*.ino' -exec cp {} "$SKETCH"/ \;

mkdir -p "$ROOT/third_party/waveshare"
cp "$TMP/repo/LICENSE" "$ROOT/third_party/waveshare/LICENSE" 2>/dev/null || true

echo "Driver files copied to $SKETCH"
ls "$SKETCH"
