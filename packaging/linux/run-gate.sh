#!/bin/sh
# Runs the Linux release gate inside an isolated headless Sway session
# (tests/ui-sway.conf). Uses the GPU render node when present (gles2), else
# wlroots' pixman renderer with Mesa's software GL for the client (llvmpipe);
# the gate report records which GL renderer qml6glsink actually ran on.
# Usage: packaging/linux/run-gate.sh ARCHIVE [validate-package.py options]
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
runtime=$(mktemp -d "${TMPDIR:-/tmp}/clipcut-gate-runtime.XXXXXX")
chmod 700 "$runtime"
export XDG_RUNTIME_DIR="$runtime" WLR_BACKENDS=headless WLR_LIBINPUT_NO_DEVICES=1
if ls /dev/dri/renderD* >/dev/null 2>&1; then export WLR_RENDERER=gles2; else export WLR_RENDERER=pixman; fi
sway -c "$root/tests/ui-sway.conf" >"$runtime/sway.log" 2>&1 &
sway_pid=$!
trap 'kill "$sway_pid" 2>/dev/null || true; rm -rf "$runtime"' EXIT INT TERM
for _ in $(seq 100); do
  socket=$(ls "$runtime" | grep -m1 '^wayland-[0-9]*$' || true)
  [ -n "$socket" ] && break
  sleep 0.1
done
if [ -z "${socket:-}" ]; then echo "run-gate: headless Sway did not start" >&2; cat "$runtime/sway.log" >&2; exit 1; fi
export WAYLAND_DISPLAY="$socket"
echo "run-gate: Sway on $WAYLAND_DISPLAY (renderer $WLR_RENDERER)"
python3 "$root/packaging/validate-package.py" "$@"
