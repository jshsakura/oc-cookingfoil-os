#!/usr/bin/env bash
# Checks every proof and writes the program `screenproof` only if all of them hold.
# After a change to src, specs or proofs, run this and commit the program with SHA256SUMS.
#   RATTLE_HOME=<the rattle-x86_64-linux folder> tools/screenproof/build.sh
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
home=${RATTLE_HOME:?the rattle-x86_64-linux folder}
wanted=f33002fbf311d44a0c1d4df229dbcbed5bdb06e401a992fb12f615fdc35747e0 # privacy-ok: public compiler fingerprint
[ "$(sha256sum "$home/bin/rattle" | cut -d' ' -f1)" = "$wanted" ] || { echo "the compiler is missing or is another build: $home/bin/rattle" >&2; exit 1; }
RATTLE_HOME=$home "$home/bin/rattle-run" --proved --release --build-only --name screenproof -o "$here/screenproof" "$here"
cd "$here" && find src specs proofs screenproof -type f | LC_ALL=C sort | xargs sha256sum > SHA256SUMS
echo "proved, program is $(stat -c %s screenproof) bytes"
