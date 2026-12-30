name: Build ESP32 Binary

on: [push, workflow_dispatch]

jobs:
  build:
    runs-on: ubuntu-latest
    steps:
      - uses: actions/checkout@v4

      - name: Setup Arduino CLI
        uses: arduino/setup-arduino-cli@v2

      - name: Install ESP32 Core & Libraries
        run: |
          arduino-cli core update-index --additional-urls https://githubusercontent.com
          arduino-cli core install esp32:esp32 --additional-urls https://githubusercontent.com
          arduino-cli lib install "LovyanGFX" "XPT2046_Touchscreen"

      - name: Compile Sketch
        run: |
          arduino-cli compile --fqbn esp32:esp32:esp32:PartitionScheme=default --export-binaries .

      - name: Upload BIN
        uses: actions/upload-artifact@v4
        with:
          name: CYD-Chess-BIN
          path: build/**/*.ino.bin

