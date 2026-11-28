#!/bin/sh
# Fails unless the installed packages are exactly those pinned in environment.lock.
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
lock="$here/environment.lock"
if ! command -v pacman >/dev/null 2>&1; then
  echo "check-environment: pacman not found; the Linux baseline is Artix x86_64 (see packaging/linux/environment.lock)" >&2
  exit 1
fi
status=0
awk '$1 == "package" { print $2, $3 }' "$lock" | while read -r name version; do
  installed=$(pacman -Q "$name" 2>/dev/null | cut -d' ' -f2 || true)
  if [ "$installed" != "$version" ]; then
    echo "check-environment: $name is ${installed:-not installed}, lock pins $version" >&2
    echo fail
  fi
done | grep -q fail && status=1
gst=$(pkg-config --modversion gstreamer-1.0)
source=$(awk '$1 == "gstreamer-source" { print $2 }' "$lock")
if [ "$gst" != "$source" ]; then
  echo "check-environment: runtime GStreamer $gst does not match gstreamer-source $source" >&2
  status=1
fi
[ "$status" -eq 0 ] && echo "check-environment: Artix environment matches environment.lock"
exit "$status"
