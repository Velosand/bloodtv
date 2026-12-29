#!/bin/sh
# Starts BloodTV from an unpacked tarball: lib/ holds the binary and libwgpu_native.so.
here=$(cd "$(dirname "$(readlink -f "$0")")" && pwd)
LD_LIBRARY_PATH="$here/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export LD_LIBRARY_PATH
exec "$here/lib/bloodtv-bin" "$@"
