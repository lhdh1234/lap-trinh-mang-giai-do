#!/bin/sh
# Installs the build headers for libsodium and SQLite WITHOUT root, into ./.deps (ignored by Git).
# Only needed when `sudo apt install libsodium-dev libsqlite3-dev` is not an option. The runtime libraries
# (libsodium23, libsqlite3-0) must already be installed; they are on a stock Ubuntu with Python/ncurses.
set -e
cd "$(dirname "$0")/.."
mkdir -p .deps/dl
(cd .deps/dl && apt-get download libsodium-dev libsqlite3-dev)
for d in .deps/dl/*.deb; do dpkg -x "$d" .deps; done
lib=/usr/lib/x86_64-linux-gnu
# the -dev packages ship symlinks to the exact runtime file name; point them at what is installed here
ln -sf "$lib/libsodium.so.23" .deps/usr/lib/x86_64-linux-gnu/libsodium.so
ln -sf "$lib/libsqlite3.so.0" .deps/usr/lib/x86_64-linux-gnu/libsqlite3.so
echo "ok: headers in .deps/usr/include, libraries linked from $lib"
