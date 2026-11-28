#!/usr/bin/env bash
# Full Linux build in the pinned Artix environment: verify the environment,
# build the custom GStreamer plugins, build ClipCut and run the unit tests.
# Usage: packaging/build-linux.sh [build-dir]   (default: build)
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
build=${1:-"$root/build"}
"$root/packaging/build-linux-deps.sh"
cmake -S "$root" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build "$build" --parallel "${CLIPCUT_JOBS:-$(nproc)}"
# Unit tests against the development tree; the packaged runtime is validated by
# packaging/validate-package.py after packaging.
QT_QPA_PLATFORM=${QT_QPA_PLATFORM:-offscreen} ctest --test-dir "$build" --output-on-failure
