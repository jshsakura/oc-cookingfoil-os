#!/usr/bin/env bash
# Fetches the outside sources the build needs into .deps (kept out of the repository).
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p .deps
get() { # name, url, tag
  [ -d ".deps/$1" ] || git clone --quiet --depth 1 --branch "$3" "$2" ".deps/$1"
}
get wamr https://github.com/bytecodealliance/wasm-micro-runtime.git WAMR-2.4.0
get lvgl https://github.com/lvgl/lvgl.git v9.5.0
# Only its decoder is compiled (ports/libwebp.cmake): posters arrive as WebP.
get libwebp https://github.com/webmproject/libwebp.git v1.6.0
# Songs from the store are Opus. Only its decoder is compiled (ports/opus.cmake).
get opus https://github.com/xiph/opus.git v1.5.2
# SSH for the shell. No release builds on the mbedTLS 4 that IDF 6 brings yet, so a commit
# of the main branch is pinned.
pin() { # name, url, commit
  [ -d ".deps/$1" ] && return
  git init --quiet ".deps/$1"
  git -C ".deps/$1" fetch --quiet --depth 1 "$2" "$3"
  git -C ".deps/$1" checkout --quiet FETCH_HEAD
}
pin libssh2 https://github.com/libssh2/libssh2.git 8e93749dc25ebf3db627500078f1c735ac991b56
tools/fetch_mtp.sh
echo "ready: .deps/wamr .deps/lvgl .deps/libwebp .deps/opus .deps/libssh2"
