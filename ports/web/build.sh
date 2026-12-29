#!/usr/bin/env bash
# Builds the page into <out>: ports/web/build.sh <out> <folder with games/> [extra source]
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
out=${1:?where the page goes}
games=${2:?folder that holds games/}
extra=${3:-}
python3 "$root/tools/notes.py"
mkdir -p "$out/build"
# The page has threads, and the linker takes only code built for shared memory: core itself is built anew, which only nightly does.
RUSTFLAGS="-C target-feature=+atomics,+bulk-memory" CARGO_TARGET_DIR="$out/build/rust" cargo +nightly build -Zbuild-std=core,panic_abort --features tablet --release --lib --quiet \
  --target wasm32-unknown-emscripten --manifest-path "$root/rust/inkpress/Cargo.toml"
docker run --rm -u "$(id -u):$(id -g)" -v "$root:$root" -v "$(readlink -f "$root/.deps"):$(readlink -f "$root/.deps")" \
  -v "$out:$out" -v "$games:$games" ${extra:+-v "$extra:$extra"} -w "$out/build" emscripten/emsdk:4.0.10 \
  bash -c "emcmake cmake -S '$here' -B . -DFOIL_GAMES='$games' -DFOIL_RUST_LIB='$out/build/rust/wasm32-unknown-emscripten/release/libinkpress.a' ${extra:+-DFOIL_EXTRA='$extra'} >/dev/null && cmake --build . -j16"
cp "$out/build/foil.js" "$out/build/foil.wasm" "$out/build/foil.data" "$here/device.html" "$here/notes.html" "$here/notes.json" "$out/"
# Link previews want a whole address for the picture; SITE_URL is where the page will be served.
sed "s|__SITE__|${SITE_URL:-}|" "$here/index.html" > "$out/index.html"
