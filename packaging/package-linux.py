#!/usr/bin/env python3
"""Assemble the portable Linux tarball from the pinned Artix x86_64 build environment.

Bundles ClipCut, Qt, GStreamer (including the custom libgstqml6.so and
libgstlibav.so), FFmpeg and their library closure. The host provides only the
documented platform: glibc, GPU drivers with GL/EGL dispatch, the Wayland
compositor and the audio service (see packaging/runtime_check.py ELF_HOST).

The package is assembled in a fresh staging directory. Dependencies are
resolved with the same library search order the launcher uses, and packaging
fails on any unresolved library or any Qt/GStreamer library resolving from the host.
"""
import argparse
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tarfile

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from bundle_notices import bundle_notices  # noqa: E402
from common import ROOT, artifact_name, copy, fresh_stage, require, write_runtime_id  # noqa: E402
from runtime_check import ELF_HOST  # noqa: E402

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--build", default=str(ROOT / "build"), help="CMake build directory")
parser.add_argument("--allow-unpinned", action="store_true",
                    help="Development only: package outside the pinned environment")
args = parser.parse_args()
build = pathlib.Path(args.build).resolve()
QT = pathlib.Path("/usr/lib/qt6")
GST = pathlib.Path("/usr/lib/gstreamer-1.0")


def fail(message):
    raise SystemExit("package-linux: " + message)


# 1. Environment and plugin provenance.
if not args.allow_unpinned:
    if subprocess.run([str(ROOT / "packaging/linux/check-environment.sh")]).returncode:
        fail("the build environment does not match packaging/linux/environment.lock")
fingerprint = subprocess.run([str(ROOT / "packaging/linux/fingerprint.sh")], capture_output=True, text=True,
                             check=True).stdout.strip()
stamp = ROOT / ".deps/gstreamer/build-fingerprint"
if not stamp.exists() or stamp.read_text().strip() != fingerprint:
    fail("the custom GStreamer plugins were built in a different environment; run packaging/build-linux-deps.sh")

# 2. Fresh staging directory.
dest = fresh_stage(artifact_name("linux"))
for name in ["clipcut", "theme_test", "mute_test", "core_test", "export_test"]:
    copy(build / name, dest / name)
for name in ["ffmpeg", "ffprobe"]:
    copy(shutil.which(name) or fail(f"{name} not found"), dest / name)
copy(GST / "gst-plugin-scanner", dest / "gst-plugin-scanner")

required_plugins = ["coreelements", "playback", "matroska", "isomp4", "audioconvert", "audioresample", "audiomixer",
                    "volume", "typefindfunctions", "opengl", "autodetect", "videoconvertscale", "pulseaudio", "alsa"]
optional_plugins = ["pipewire", "va"]  # need the host's PipeWire service / VA-API driver
for plugin in required_plugins:
    copy(GST / f"libgst{plugin}.so", dest / "gstreamer" / f"libgst{plugin}.so")
for plugin in optional_plugins:
    if (GST / f"libgst{plugin}.so").exists():
        copy(GST / f"libgst{plugin}.so", dest / "gstreamer" / f"libgst{plugin}.so")
for name in ["libgstqml6.so", "libgstlibav.so"]:
    copy(ROOT / ".deps/gstreamer" / name, dest / "gstreamer" / name)

# Qt: Wayland platform and its client integrations, image formats, QML imports.
for directory in ["platforms", "wayland-graphics-integration-client", "wayland-decoration-client",
                  "wayland-shell-integration", "imageformats", "tls"]:
    for src in sorted((QT / "plugins" / directory).glob("*.so")):
        if directory == "platforms" and not src.name.startswith("libqwayland"): continue
        copy(src, dest / "plugins" / directory / src.name)
for name in ["QtQuick", "QtQml", "Qt"]:
    shutil.copytree(QT / "qml" / name, dest / "qml" / name, dirs_exist_ok=True)
(dest / "qt.conf").write_text("[Paths]\nPrefix=.\nPlugins=plugins\nQmlImports=qml\n")

# 3. ELF closure in the launcher's layout: bundle lib/ first, host platform last.
env = dict(os.environ, LD_LIBRARY_PATH=str(dest / "lib"))


def elf_files():
    for path in dest.rglob("*"):
        if path.is_file() and not path.is_symlink():
            with open(path, "rb") as handle:
                if handle.read(4) == b"\x7fELF": yield path


seen = set()
while True:
    pending = [p for p in elf_files() if p not in seen]
    if not pending: break
    for path in pending:
        seen.add(path)
        output = subprocess.run(["ldd", str(path)], env=env, capture_output=True, text=True).stdout
        for name, resolved in re.findall(r"^\s*(\S+) => (/.*?) \(0x[0-9a-f]+\)$", output, re.M):
            name = pathlib.PurePosixPath(name).name  # the loader is printed by path
            if ELF_HOST.match(name): continue
            target = dest / "lib" / name
            if not target.exists() and dest not in pathlib.Path(resolved).resolve().parents:
                copy(pathlib.Path(resolved).resolve(), target)

# Bundled libraries resolve through the package layout only: drop any
# RPATH/RUNPATH copied from the build environment (ClipCut's own $ORIGIN/lib stays).
for path in elf_files():
    if path.name in ("clipcut", "theme_test", "mute_test", "core_test", "export_test"): continue
    if subprocess.run(["patchelf", "--print-rpath", str(path)], capture_output=True, text=True).stdout.strip():
        subprocess.run(["patchelf", "--remove-rpath", str(path)], check=True)
for name in ["gst-plugin-scanner", "ffmpeg", "ffprobe"]:
    # Standalone helpers find the bundled libraries themselves, launcher or not.
    subprocess.run(["patchelf", "--force-rpath", "--set-rpath", "$ORIGIN/lib", str(dest / name)], check=True)

# 4. Launcher: any working directory, paths with spaces, symlinked launches.
launcher = dest / "clipcut.sh"
launcher.write_text("""#!/bin/sh
# Portable ClipCut launcher. ClipCut isolates its packaged Qt/GStreamer runtime
# itself; this wrapper only locates the package from any working directory.
set -eu
CLIPCUT_LAUNCHER=$(readlink -f -- "$0")
CLIPCUT_DIR=$(dirname -- "$CLIPCUT_LAUNCHER")
exec "$CLIPCUT_DIR/clipcut" "$@"
""")
launcher.chmod(0o755)

# 5. Explicit required components, then the dependency gate.
require(dest, ["clipcut", "clipcut.sh", "gst-plugin-scanner", "ffmpeg", "ffprobe", "qt.conf",
               "gstreamer/libgstqml6.so", "gstreamer/libgstlibav.so", "gstreamer/libgstopengl.so",
               "plugins/wayland-shell-integration/libxdg-shell.so",
               "plugins/wayland-graphics-integration-client/libqt-plugin-wayland-egl.so",
               "qml/QtQuick/Controls", "qml/QtQuick/Layouts", "qml/QtQuick/Window", "qml/QtQuick/Templates", "qml/QtQml",
               "lib/libQt6Core.so.6", "lib/libQt6Quick.so.6", "lib/libQt6WaylandClient.so.6", "lib/libgstreamer-1.0.so.0",
               "lib/libgstgl-1.0.so.0"])
if not list((dest / "plugins/platforms").glob("libqwayland*.so")):
    fail("no Qt Wayland platform plugin was bundled")
if subprocess.run([sys.executable, str(ROOT / "packaging/runtime_check.py"), "elf", str(dest)]).returncode:
    fail("ELF dependency check failed (see errors above)")

licenses = pathlib.Path("/usr/share/licenses")
for name in ["qt6-base", "qt6-declarative", "qt6-wayland", "qt6-svg", "gstreamer", "gst-plugins-base",
             "gst-plugins-good", "gst-plugins-bad", "gst-libav", "ffmpeg"]:
    if (licenses / name).exists(): shutil.copytree(licenses / name, dest / "licenses" / name, dirs_exist_ok=True)
copy(ROOT / "packaging/linux/environment.lock", dest / "environment.lock")
bundle_notices(ROOT, dest)
write_runtime_id(dest, ["clipcut", "gst-plugin-scanner", "lib/*", "gstreamer/*", "plugins/**/*", "qml/**/*"])
archive = dest.with_name(dest.name + ".tar.gz")
archive.unlink(missing_ok=True)
with tarfile.open(archive, "w:gz") as tar:
    tar.add(dest, arcname=dest.name)
print(archive)
