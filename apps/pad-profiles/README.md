# Pad Profiles for the P4 tablet

This change needs the matching P4 OS build. Stock 0.2.86 lacks the `pad_profile` import. The editor runs from SD and has no game save, network access or background task. The OS applies profiles even when the editor is closed.

## Install

From the repository root with Python 3, Pillow and the usual Foil build tools available:

```sh
python3 tools/foil/build.py apps/pad-profiles PadProfiles.foil
python3 apps/pad-profiles/package.py PadProfiles.foil PadProfiles-SD.zip
```

Extract the zip at the SD root. This installs `cookingfoil/games/PadProfiles.foil` and `cookingfoil/config/pad-manager.sha`. Keep both names. The latter is the 32-byte SHA-256 digest of the uncompressed Wasm. Installing this file authorizes that editor program on a trusted card. It is an owner-controlled allowlist, not publisher authentication. Install only a pair you trust. For a different build replace both files. Removing the digest disables editing after the app closes. The OS can still read existing mappings.

## Use

1. Connect a BLE controller in Settings or attach a supported USB receiver. Open 패드 프로필 in landscape (1024 × 600).
2. Choose the connected device. Tap 이름 변경 and enter a name with the Korean word shortcuts, letters, digits and punctuation. 완료 returns to the editor.
3. Tap a game function, press one physical button, then release. The lower label identifies the source. Assigning an occupied button swaps the two functions. 기본 배치 resets the draft. 저장 commits it. Leave using the board or touchscreen system key.
4. The saved list supports offline renaming and deletion. Deleting a profile leaves pairing intact and restores the existing OS mapping. The legacy Bluetooth and UART mappings remain separate. When a profile exists it takes precedence over them.

## Details and limits

- The API requires a foreground `PadProfiles.foil`, the `pad.manage` declaration and matching Wasm digest. Callers never supply OS paths or see raw Bluetooth addresses or USB serial numbers. `tools/foil/pad_profile.h` defines the ABI. Only USB and BLE inputs already decoded by the host are supported. Mouse motion is not a direction.
- BLE keys use peer identity address and advertised name (including mode). Changing either can require registration again. Bluetooth still remembers one active pairing. A previously saved profile applies when that device connects again, including after manual selection.
- USB uses VID/PID, revision, interface and serial descriptor when available. Identical receivers without distinct serials share a mapping. A dongle may hide the identity of its wireless controller.
- The two inputs are mapped separately before union for one player. Directions are digital. Normalized sources can include button usages 14/15 and selected consumer controls. There is no promise of independent axes or universal HID support.
- Each device has two alternating 160-byte records under `cookingfoil/config/gamepads` with a generation and checksum. SD allocation units can be larger. Removal or invalid records fall back to OS defaults on rescan. Avoid removing the card while writing or while the SD app runs. Keep a backup before testing experimental firmware.

## Tests

Run from the repository root. Use an empty temporary directory for the C test.

```sh
node tests/pad_profiles_app.js PadProfiles.foil
tmp=$(mktemp -d)
mkdir "$tmp/config"
cc -Icore tests/pad_profiles_test.c core/sha256.c ports/esp32p4-tablet/main/pad_profiles.c -pthread -o "$tmp/profile-test"
(cd "$tmp" && ./profile-test)
cc -Icore tests/pad_test.c core/pad.c -o "$tmp/pad-test"
"$tmp/pad-test"
```

On hardware, check saving and reboot, a switch between two paired devices, USB replug, simultaneous USB and BLE, and fallback after booting without SD. Verify that an editor with a missing digest cannot write. Check input in an actual game after closing the editor.
