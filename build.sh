#!/usr/bin/env bash
# One-step Linux build. In the pinned Artix release environment (CI, or a
# machine set up with packaging/linux/provision.sh) this makes the release
# package; anywhere else it makes a personal build from the system's own
# Qt/GStreamer/FFmpeg without changing the system.
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")"
if [[ -x /usr/bin/pacman ]] && packaging/linux/check-environment.sh >/dev/null 2>&1; then
  echo "== Pinned release environment: release build"
  packaging/build-linux.sh
  python3 packaging/package-linux.py
else
  echo "== Not the pinned release environment: personal build from this system's libraries"
  packaging/build-linux-local.sh
fi
echo
echo "Package ready: $(ls -t "$PWD"/dist/ClipCut-*-linux-x64.tar.gz | head -1)"
