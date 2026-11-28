#!/bin/sh
# Prints the identity of the Linux build environment. It keys the Meson build
# directories of the custom GStreamer plugins and is stamped next to the built
# plugins, so a Qt, GStreamer, FFmpeg, compiler or image change rebuilds them
# and packaging refuses plugins from a different environment.
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
{
  cat "$here/environment.lock" "$here/../gstreamer-sources.lock"
  printf 'image=%s\n' "${CLIPCUT_BUILD_IMAGE:-}"
  pacman -Q qt6-base qt6-declarative qt6-wayland gstreamer gst-plugins-base-libs gst-plugins-bad-libs ffmpeg gcc glibc 2>/dev/null || true
  for module in Qt6Core Qt6Quick Qt6WaylandClient gstreamer-1.0 gstreamer-gl-1.0 libavcodec libavformat; do
    printf '%s=%s\n' "$module" "$(pkg-config --modversion "$module" 2>/dev/null || echo none)"
  done
  ${CC:-cc} --version 2>/dev/null | head -1
  ${CXX:-c++} --version 2>/dev/null | head -1
} | sha256sum | cut -c1-24
