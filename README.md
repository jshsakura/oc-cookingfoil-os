# CookingFoil OS (ESP32)

> [한국어](README.ko.md)

The ESP32 edition of [CookingFoil](https://github.com/jshsakura/oc-cookingfoil) — a self-contained handheld game OS that connects to your personal CookingFoil server (Hub) over Wi-Fi to browse, download, compress, and play retro and custom games offline.

## Supported Hardware

| Board | Chip | Display | Flash | Storage |
|---|---|---|---|---|
| **Waveshare ESP32-S3-Touch-AMOLED-1.75C** | ESP32-S3R8 (8MB PSRAM) | 1.75" 466×466 Round AMOLED | 32MB | ~26MB |
| **Waveshare ESP32-S3-Touch-AMOLED-1.75** | ESP32-S3R8 (8MB PSRAM) | 1.75" 466×466 Round AMOLED | 16MB | ~10MB |
| **Waveshare ESP32-S3-Touch-AMOLED-2.16** (built, not yet run on a board) | ESP32-S3R8 (8MB PSRAM) | 2.16" 480×480 Square AMOLED | 16MB | ~10MB |
| **Waveshare ESP32-P4 7" Tablet** *(in progress)* | ESP32-P4 + ESP32-C6 | 7" 1024×600 IPS | 32MB | — |

Both **1.75 (16MB)** and **1.75C (32MB)** run the exact same firmware binary (`cookingfoil-os-s3.bin`); only the partition table differs for the flash size.

## Features

- **Playable Systems**: Game Boy / Game Boy Color (`gnuboy`), NES / Famicom (`nofrendo`), and homebrew: full-screen `.foil` apps and WASM-4 cartridges (`WAMR`).
- **Automatic Rust Game Compression**: Compresses downloaded games in the background while idle (averaging ~44% of original size) and decompresses only needed blocks on the fly while playing.
- **Hub Integration**: Wi-Fi setup via phone AP/QR code, QR device pairing, library browsing, box art posters, game info, saves, and AI chat/voice.
- **Safe Wi-Fi OTA Updates**: Uses a compact 5MB main OS slot (`ota_0`) + 896KB safe updater (`ota_1`) to maximize game storage while remaining brick-proof if power drops mid-update. Check and install updates from **Settings → Version**.
- **Built-in Tools & Lock Clocks**: Multiple lock-screen clock & weather faces, time-of-day auto brightness, touch calibration, Bluetooth time sync, and storage cleanup.

## Installation

### 1. Web USB Installer (Recommended)

Open the **ESP32** tab on your CookingFoil server in Chrome or Edge (HTTPS), click **CookingFoil OS**, and use **Install over USB**:

- **Clean Install (auto partition)**: Automatically detects whether your board has 16MB (`1.75`) or 32MB (`1.75C`) flash and flashes the bootloader, matching partition table, OS, and safe updater in one click.
- **USB Update (keep games)**: Updates only `ota_0` (`0x20000`), keeping all games, saves, and settings intact.

### 2. Command Line (`esptool`)

Download the release assets from [GitHub Releases](https://github.com/jshsakura/oc-cookingfoil-os/releases).

**Update existing board (keeps games & saves):**
```bash
esptool --chip esp32s3 write-flash 0x20000 cookingfoil-os-s3.bin
```

**Clean install (32MB 1.75C — use `partition-table-16mb.bin` and `--flash-size 16MB` for 16MB 1.75):**
```bash
esptool --chip esp32s3 erase-flash
esptool --chip esp32s3 write-flash --flash-mode dio --flash-freq 80m --flash-size 32MB \
  0x0 bootloader.bin \
  0x8000 partition-table-32mb.bin \
  0xf000 ota_data_initial.bin \
  0x20000 cookingfoil-os-s3.bin \
  0x520000 cookingfoil_updater.bin
```

## Project Layout

```
core/                   Shared OS, LVGL UI, engines, Hub client, Rust compression bridge
rust/inkpress/          Rust block-compressed game & outline packer
ports/esp32s3-round/    Waveshare ESP32-S3 1.75 / 1.75C firmware + 16MB/32MB partition tables
ports/esp32s3-updater/  Compact 896KB safe Wi-Fi OTA updater (lives in ota_1)
ports/esp32p4-tablet/   ESP32-P4 tablet firmware: 8.5MB for the system, 1.5MB for its updater
ports/esp32p4-updater/  The same updater for the tablet, without the network
ports/esp32p4-tablet/   ESP32-P4 7" tablet port (WIP)
ports/host/             PC simulator & automated screen/unit tests
ports/web/              WebAssembly browser preview build
docs/                   Architecture notes and .foil format docs
```

## Building from Source

Requires **ESP-IDF v6.0.2** and **Rust** (`cargo`).

```bash
# Safe Wi-Fi updater (ota_1)
cd ports/esp32s3-updater && idf.py build

# Main OS (ota_0)
cd ports/esp32s3-round && idf.py build
```

See [docs/PLAN.md](docs/PLAN.md) and [docs/FOIL.md](docs/FOIL.md) for architecture and `.foil` app details.
