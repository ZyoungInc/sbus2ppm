#!/bin/sh
set -eu

cd "$(dirname "$0")"
mkdir -p build
SDCC_BIN=${SDCC_BIN:-sdcc}

"$SDCC_BIN" -mmcs51 --model-small --opt-code-speed \
    --iram-size 256 --xram-size 1024 --code-size 8192 \
    -Iinclude --out-fmt-ihx \
    src/main.c -o build/sbus2ppm.ihx
cp build/sbus2ppm.ihx build/sbus2ppm.hex
echo "HEX: build/sbus2ppm.hex"
