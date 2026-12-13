#!/usr/bin/env bash
# Usage: ./tools/build-and-upload.sh <serial-port>     e.g. /dev/ttyACM0  or  COM5
set -e
PORT="${1:?Usage: $0 <serial-port>}"
SKETCH="$(dirname "$0")/../firmware/emo_robot_v10_fixed"
arduino-cli compile --fqbn esp32:esp32:esp32c3 "$SKETCH"
arduino-cli upload  --fqbn esp32:esp32:esp32c3 -p "$PORT" "$SKETCH"
