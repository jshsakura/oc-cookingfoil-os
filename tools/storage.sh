#!/usr/bin/env bash
# Builds the storage image (games, saves, settings) from a folder and writes it to the device.
#   tools/storage.sh <folder with games/> [serial port]
# Everything on the device's storage is replaced.
set -euo pipefail
src=${1:?folder to put on the device}
port=${2:-/dev/ttyACM0}
: "${IDF_PATH:?run the ESP-IDF export script first}"
out=$(mktemp -d)
trap 'rm -rf "${out:?}"' EXIT
mkdir -p "$src/games" "$src/saves" "$src/config"
python "$IDF_PATH/components/fatfs/wl_fatfsgen.py" "$src" --output_file "$out/storage.bin" \
  --partition_size $((0x15e0000)) --sector_size 4096 --long_name_support
python -m esptool --chip esp32s3 -p "$port" write-flash 0xa20000 "$out/storage.bin"
