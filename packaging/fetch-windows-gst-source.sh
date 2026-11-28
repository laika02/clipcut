#!/usr/bin/env bash
# Prints the checksum-verified gst-plugins-bad source matching the locked Windows GStreamer.
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
version=$(sed -n 's/^Version: //p' "$root/.deps/windows/mingw64/lib/pkgconfig/gstreamer-1.0.pc" | tr -d '\r')
exec "$root/packaging/fetch-gst-source.sh" gst-plugins-bad "$version"
