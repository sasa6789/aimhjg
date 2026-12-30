name: Build ESP32 Firmware
on:
  push:
  workflow_dispatch:
jobs:
  build:
    runs-on: ubuntu-latest
    steps:
      - uses: actions/checkout@v4
      - uses: arduino/setup-arduino-cli@v2
      - run: |
          D="espressif"
          U="https://${D}.github.io/arduino-esp32/package_esp32_index.json"
          arduino-cli config init
          arduino-cli config add board_manager.additional_urls "$U"
          arduino-cli core update-index
          arduino-cli core install esp32:esp32
          mkdir -p sketch_dir build
          cp *.ino sketch_dir/sketch_dir.ino
          arduino-cli compile --fqbn esp32:esp32:esp32 --output-dir build sketch_dir
      - uses: actions/upload-artifact@v4
        with:
          name: esp32-chess-firmware
          path: build/*.bin
