#!/usr/bin/env bash
# Personal Linux build on your own Artix/Arch system: no container, no changes
# to the system. Uses the installed Qt, GStreamer and FFmpeg (not the pinned
# release environment), builds the plugins for that GStreamer version, builds
# and tests ClipCut, then writes dist/ClipCut-<version>-linux-x64.tar.gz.
#   sudo pacman -S --needed base-devel cmake ninja meson qt6-base qt6-declarative \
#       qt6-wayland gstreamer gst-plugins-base gst-plugins-good gst-plugins-bad ffmpeg patchelf python
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
missing=()
for tool in cmake ninja meson pkg-config patchelf python3 ffmpeg curl; do command -v "$tool" >/dev/null || missing+=("$tool"); done
for module in Qt6Quick Qt6WaylandClient gstreamer-1.0 gstreamer-gl-1.0 libavcodec; do pkg-config --exists "$module" || missing+=("$module"); done
if (( ${#missing[@]} )); then
  echo "build-linux-local: missing: ${missing[*]}" >&2
  echo "Install the build dependencies with:" >&2
  echo "  sudo pacman -S --needed base-devel cmake ninja meson qt6-base qt6-declarative qt6-wayland gstreamer gst-plugins-base gst-plugins-good gst-plugins-bad ffmpeg patchelf python" >&2
  exit 1
fi
export CLIPCUT_ALLOW_UNPINNED=1
"$root/packaging/build-linux.sh"
python3 "$root/packaging/package-linux.py" --allow-unpinned
