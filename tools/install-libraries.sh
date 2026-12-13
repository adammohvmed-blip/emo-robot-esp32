#!/usr/bin/env bash
# EMO Robot — installs the ESP32 core and the Arduino libraries the sketch needs.
# Requires arduino-cli: https://arduino.github.io/arduino-cli/
set -e
arduino-cli core update-index
arduino-cli core install esp32:esp32
arduino-cli lib install "Adafruit GFX Library" "Adafruit SSD1306" "ArduinoJson" "WiFiManager" "WebSockets"
echo "Done. NOTE: the sketch needs ArduinoJson 7.x."
