#!/usr/bin/env bash
# Usage: fetch-gst-source.sh PROJECT VERSION
# Downloads PROJECT-VERSION.tar.xz from gstreamer.freedesktop.org, verifies it
# against packaging/gstreamer-sources.lock and prints the extracted source path.
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
project=$1 version=$2
name="$project-$version.tar.xz"
expected=$(awk -v n="$name" '$2 == n { print $1 }' "$root/packaging/gstreamer-sources.lock")
if [[ -z "$expected" && -n "${CLIPCUT_ALLOW_UNPINNED:-}" ]]; then
  # Unpinned personal builds only: use the checksum upstream publishes beside the archive.
  expected=$(curl -fsSL --retry 3 "https://gstreamer.freedesktop.org/src/$project/$name.sha256sum" | awk '{ print $1 }')
  echo "fetch-gst-source: $name is not in the lock; verifying against upstream checksum $expected" >&2
fi
if [[ -z "$expected" ]]; then
  echo "fetch-gst-source: $name has no checksum in packaging/gstreamer-sources.lock" >&2; exit 1
fi
cache="$root/.deps/sources"
mkdir -p "$cache"
archive="$cache/$name"
if [[ ! -f "$archive" ]]; then
  curl -fL --retry 3 "https://gstreamer.freedesktop.org/src/$project/$name" -o "$archive.partial" >&2
  mv "$archive.partial" "$archive"
fi
actual=$(sha256sum "$archive" | cut -d' ' -f1)
if [[ "$actual" != "$expected" ]]; then
  echo "fetch-gst-source: checksum mismatch for $name: expected $expected, got $actual" >&2
  rm -f "$archive"; exit 1
fi
source="$cache/$project-$version"
# Re-extract unless the tree was extracted from this exact archive.
if [[ ! -f "$source/.clipcut-source-sha256" || "$(cat "$source/.clipcut-source-sha256")" != "$expected" ]]; then
  rm -rf "$source"
  tar -xJf "$archive" -C "$cache"
  echo "$expected" > "$source/.clipcut-source-sha256"
fi
printf '%s\n' "$source"
