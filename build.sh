#!/bin/sh
# Build the Marquee firmware, and upload it to a Matrix Portal S3.
#
#   ./build.sh            configure and compile
#   ./build.sh upload     configure, compile and upload to the first /dev/cu.usbmodem*
#   ./build.sh monitor    open the serial monitor (115200 baud)
#
# Needs arduino-cli with the esp32 core 3.3.x and the libraries listed in README.md,
# Python 3.11+ and git. Settings: marquee.config.toml; Wi-Fi and token: secrets.toml.
set -e
cd "$(dirname "$0")"
SKETCH=$(pwd)

case "${1:-compile}" in
  compile) UPLOAD=0 ;;
  upload) UPLOAD=1 ;;
  monitor)
    PORT=$(ls /dev/cu.usbmodem* 2>/dev/null | head -1)
    [ -n "$PORT" ] || { echo "No board found." >&2; exit 1; }
    exec arduino-cli monitor -p "$PORT" -c baudrate=115200 ;;
  *) echo "Usage: $0 [compile|upload|monitor]" >&2; exit 2 ;;
esac

if [ "$UPLOAD" = 1 ]; then
  python3 tools/configure.py --require-secrets
else
  python3 tools/configure.py
fi
. build/build.env

arduino-cli compile --clean -b "$FQBN" \
  --build-property "compiler.cpp.extra_flags=-DS3_LCD_DIV_NUM=$LCD_DIV" \
  --output-dir build/out "$SKETCH"

if [ "$UPLOAD" = 1 ]; then
  PORT=$(ls /dev/cu.usbmodem* 2>/dev/null | head -1)
  if [ -z "$PORT" ]; then
    echo "No board found. Plug in the Matrix Portal (or hold BOOT, tap RESET, release BOOT)." >&2
    exit 1
  fi
  arduino-cli upload -b "$FQBN" -p "$PORT" --input-dir build/out "$SKETCH"
fi
