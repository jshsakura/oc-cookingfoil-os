#!/usr/bin/env bash
# Fetches TinyUSB into .deps for the build with file transfer over USB (-DFOIL_MTP=1).
# It is the Espressif copy, at the commit their component 0.21.0~6 was made from: the
# first line of releases whose device side knows MTP.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p .deps
if [ ! -d .deps/tinyusb ]; then
  git init --quiet .deps/tinyusb
  git -C .deps/tinyusb fetch --quiet --depth 1 https://github.com/espressif/tinyusb.git ab2826e0a23c14545e82aba1f3d4c68828937d91
  git -C .deps/tinyusb checkout --quiet FETCH_HEAD
fi
# Built as a plain folder of sources: with its manifest the component manager would count
# it among the managed ones and rewrite the lock file the other builds share.
rm -f .deps/tinyusb/idf_component.yml
echo "ready: .deps/tinyusb"
