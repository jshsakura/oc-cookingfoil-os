#!/usr/bin/env bash
# Runs tests/shell_test.c on the SSH stack of the boards instead of the PC's: the pinned
# libssh2 with ports/idf/libssh2/mbedtls4.h, on the mbedTLS 4 inside IDF, built for this
# machine. It is how the key exchange of a board is tested without a board.
#
#   IDF_PATH=<esp-idf 6> tests/shell_on_mbedtls4.sh <folder for the build>
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=${1:?where to build}
tls=${IDF_PATH:?IDF_PATH}/components/mbedtls/mbedtls
psa=$tls/tf-psa-crypto
ssh=$root/.deps/libssh2
mkdir -p "$out/psa" "$out/ssh" "$out/old/mbedtls"

# IDF's copy of the library still asks for some headers by the names they had before they
# became private, and IDF answers with headers of its own for the chip. Here they forward.
for header in "$psa"/drivers/builtin/include/mbedtls/private/*.h; do
  echo "#include \"mbedtls/private/$(basename "$header")\"" > "$out/old/mbedtls/$(basename "$header")"
done
inc="-I$psa/include -I$psa/drivers/builtin/include -I$tls/include -I$psa/dispatch -I$out/old"
ls "$psa"/core/*.c "$psa"/drivers/builtin/src/*.c "$psa"/extras/*.c "$psa"/utilities/*.c "$psa"/platform/*.c |
  xargs -P 16 -I{} sh -c 'cc -O2 -w -c '"$inc -I$psa/core -I$psa/drivers/builtin/src -I$psa/extras -I$psa/utilities -I$psa/platform"' {} -o '"$out"'/psa/$(basename {} .c).o'

bridge=$root/ports/idf/libssh2
for name in agent bcrypt_pbkdf chacha channel cipher-chachapoly comp crypt global hostkey keepalive kex \
    knownhost mac mbedtls misc packet pem poly1305 publickey scp session sftp transport userauth \
    userauth_kbd_packet version; do echo "$ssh/src/$name.c"; done |
  xargs -P 16 -I{} sh -c 'cc -O2 -w -c -DHAVE_CONFIG_H -DLIBSSH2_MBEDTLS '"$inc -I$ssh/include -I$ssh/src -I$bridge -include $bridge/mbedtls4.h"' {} -o '"$out"'/ssh/$(basename {} .c).o'
cc -O2 -w -c $inc "$bridge/mbedtls4.c" -o "$out/ssh/mbedtls4.o"
# The one thing libssh2 takes from outside the crypto half of mbedTLS is the text of an
# error about a key file, which this test never loads.
echo 'void mbedtls_strerror(int code, char *out, unsigned long size) { (void) code; if (size) out[0] = 0; }' |
  cc -O2 -c -x c - -o "$out/ssh/strerror.o"

cc -O2 -g -Wall -Wextra -I"$root/core" -I"$ssh/include" -DFOIL_TABLET=1 -DFOIL_TESTS="\"$root/tests\"" \
  "$root/tests/shell_test.c" "$root/core/shell.c" "$root/core/ed25519.c" "$root/core/term.c" "$root/ports/shell_canned.c" \
  "$root/ports/shell_libssh2.c" "$root/ports/host/shell.c" "$out"/ssh/*.o "$out"/psa/*.o -lpthread -o "$out/shell_test"
"$out/shell_test"
