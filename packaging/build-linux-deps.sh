#!/usr/bin/env bash
# Builds ClipCut's custom GStreamer plugins for Linux from checksum-verified
# upstream sources that match the runtime GStreamer version exactly:
#   libgstqml6.so   (gst-plugins-good, Qt 6 Quick/Wayland/EGL sink: qml6glsink)
#   libgstlibav.so  (gst-libav, against the environment's FFmpeg)
# Output: .deps/gstreamer/{libgstqml6.so,libgstlibav.so,build-fingerprint}
#
# Meson build directories are keyed by the environment fingerprint
# (packaging/linux/fingerprint.sh), so a Qt/GStreamer/FFmpeg/compiler/image
# change configures fresh build directories instead of reusing stale binaries.
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
lock="$root/packaging/linux/environment.lock"
version=$(awk '$1 == "gstreamer-source" { print $2 }' "$lock")
runtime=$(pkg-config --modversion gstreamer-1.0)
if [[ "$runtime" != "$version" && -n "${CLIPCUT_ALLOW_UNPINNED:-}" ]]; then
  # Personal builds: plugins must match the GStreamer they load into, so build
  # the source of the installed version (checksum from upstream, see fetch-gst-source.sh).
  echo "build-linux-deps: unpinned build: using this system's GStreamer $runtime (lock pins $version)" >&2
  version=$runtime
elif [[ "$runtime" != "$version" ]]; then
  echo "build-linux-deps: runtime GStreamer is $runtime but environment.lock pins sources $version." >&2
  echo "Build in the pinned environment (packaging/linux/provision.sh) or update the lock." >&2
  exit 1
fi
if [[ -z "${CLIPCUT_ALLOW_UNPINNED:-}" ]]; then
  "$root/packaging/linux/check-environment.sh"
fi
fingerprint=$("$root/packaging/linux/fingerprint.sh")
work="$root/.deps/linux-build/$fingerprint"
out="$root/.deps/gstreamer"
mkdir -p "$work" "$out"
echo "build-linux-deps: environment fingerprint $fingerprint" >&2

for project in gst-plugins-good gst-libav; do
  source=$("$root/packaging/fetch-gst-source.sh" "$project" "$version")
  args=(--prefix=/usr --libdir=lib --buildtype=release -Dtests=disabled -Ddoc=disabled)
  if [[ "$project" == gst-plugins-good ]]; then
    args+=(-Dnls=disabled -Dauto_features=disabled -Dqt6=enabled -Dqt-wayland=enabled -Dqt-egl=enabled -Dqt-x11=disabled -Dexamples=disabled)
  fi
  build="$work/$project-build"
  # A failed configure leaves a partial directory: start it over.
  if [[ ! -f "$build/build.ninja" ]]; then rm -rf "$build"; meson setup "$build" "$source" "${args[@]}"; fi
  meson compile -C "$build" -j "${CLIPCUT_JOBS:-$(nproc)}"
  # Install into a scratch root: Meson strips build-tree RUNPATHs on install,
  # so the bundled plugins resolve dependencies only through the package layout.
  stage="$work/$project-install"
  rm -rf "$stage"
  meson install -C "$build" --destdir "$stage" --no-rebuild >/dev/null
  if [[ "$project" == gst-plugins-good ]]; then plugin=libgstqml6.so; else plugin=libgstlibav.so; fi
  install -m 0755 "$stage/usr/lib/gstreamer-1.0/$plugin" "$out/$plugin"
done
echo "$fingerprint" > "$out/build-fingerprint"
echo "build-linux-deps: plugins in $out" >&2
