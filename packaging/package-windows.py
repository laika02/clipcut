#!/usr/bin/env python3
"""Assemble the portable Windows ZIP from a native build made with the pinned MSYS2 prefix.

The application, tests and the Qt D3D11 sink must be compiled by the gcc inside
.deps/windows/mingw64 (see packaging/build-windows.py) so that every bundled
compiler runtime DLL comes from the same locked packages the code was built
against. The package is assembled in a fresh staging directory, then checked:
required components, PE import closure, and every imported symbol.
"""
import argparse
import hashlib
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys
import zipfile

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from bundle_notices import bundle_notices  # noqa: E402
from common import ROOT, artifact_name, copy, fresh_stage, require, write_runtime_id  # noqa: E402

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--build", default=str(ROOT / "build-windows"), help="CMake build directory")
parser.add_argument("--allow-cross-build", action="store_true",
                    help="Development only: accept a build not compiled by the pinned prefix gcc")
args = parser.parse_args()
build = pathlib.Path(args.build).resolve()
prefix = ROOT / ".deps/windows/mingw64"
lock_path = ROOT / "packaging/windows-dependencies.lock.json"
lock = json.loads(lock_path.read_text())


def fail(message):
    raise SystemExit("package-windows: " + message)


# 1. The dependency prefix must be exactly the locked package set.
stamp = prefix / "clipcut-lock.sha256"
expected = hashlib.sha256(json.dumps(dict(sorted(lock.items())), sort_keys=True).encode()).hexdigest()
if not stamp.exists() or stamp.read_text().strip() != expected:
    fail(f"{prefix} does not match {lock_path.name}; run python packaging/fetch_msys.py")


# 2. The build must come from the prefix's own gcc, matching the locked C++ runtime.
def locked_version(package):
    entry = lock.get("mingw-w64-x86_64-" + package)
    if not entry: fail(f"{package} is not in {lock_path.name}")
    return re.match(rf"mingw-w64-x86_64-{re.escape(package)}-(.+)-any\.pkg\.tar\.zst", entry["file"]).group(1)


compiler_info = next(build.glob("CMakeFiles/*/CMakeCXXCompiler.cmake"), None)
if not compiler_info: fail(f"{build} is not a configured CMake build directory")
compiler_text = compiler_info.read_text()
compiler = pathlib.Path(re.search(r'set\(CMAKE_CXX_COMPILER "([^"]+)"', compiler_text).group(1))
gcc_version, runtime_version = locked_version("gcc"), locked_version("cc-libs")
if gcc_version != runtime_version:
    fail(f"locked gcc {gcc_version} does not match locked C++ runtime cc-libs {runtime_version}")
native = prefix.resolve() in compiler.resolve().parents
if not native and not args.allow_cross_build:
    fail(f"{build} was compiled with {compiler}, not the pinned prefix gcc ({prefix / 'bin'}). "
         "Mixing toolchains is what broke libgstqt6d3d11.dll in v0.1; build with packaging/build-windows.py.")
if native:
    version = re.search(r'CMAKE_CXX_COMPILER_VERSION "([^"]+)"', compiler_text).group(1)
    if not gcc_version.startswith(version + "-"):
        fail(f"build used gcc {version}, the lock pins {gcc_version}")

# 3. Assemble in a fresh staging directory.
dest = fresh_stage(artifact_name("windows"))
for name in ["clipcut.exe", "theme_test.exe", "mute_test.exe", "core_test.exe", "export_test.exe"]:
    copy(build / name, dest / name)
for name in ["ffmpeg.exe", "ffprobe.exe"]:
    copy(prefix / "bin" / name, dest / name)
plugins = ["coreelements", "playback", "matroska", "isomp4", "audioconvert", "audioresample", "audiomixer", "volume",
           "typefindfunctions", "libav", "d3d11", "wasapi2", "autodetect"]
for plugin in plugins:
    copy(prefix / "lib/gstreamer-1.0" / f"libgst{plugin}.dll", dest / "gstreamer" / f"libgst{plugin}.dll")
copy(build / "libgstqt6d3d11.dll", dest / "gstreamer/libgstqt6d3d11.dll")
copy(prefix / "libexec/gstreamer-1.0/gst-plugin-scanner.exe", dest / "gst-plugin-scanner.exe")
copy(prefix / "share/qt6/plugins/platforms/qwindows.dll", dest / "plugins/platforms/qwindows.dll")
for name in ["QtQuick", "QtQml", "Qt"]:
    src = prefix / "share/qt6/qml" / name
    if src.exists(): shutil.copytree(src, dest / "qml" / name, dirs_exist_ok=True)
(dest / "qt.conf").write_text("[Paths]\nPlugins=plugins\nQmlImports=qml\n")

# PE dependency closure from the locked prefix only.
providers = {p.name.lower(): p for p in (prefix / "bin").glob("*.dll")}
objdump = shutil.which("x86_64-w64-mingw32-objdump") or shutil.which("objdump") or str(prefix / "bin/objdump.exe")
seen = set()
while True:
    pending = [p for p in dest.rglob("*") if p.suffix.lower() in (".exe", ".dll") and p not in seen]
    if not pending: break
    for p in pending:
        seen.add(p)
        info = subprocess.check_output([objdump, "-p", str(p)], text=True)
        for dll in re.findall(r"DLL Name: (\S+)", info):
            src = providers.get(dll.lower())
            if src and not (dest / src.name).exists(): copy(src, dest / src.name)

# 4. Required components and the full import/symbol check.
require(dest, ["clipcut.exe", "gst-plugin-scanner.exe", "ffmpeg.exe", "ffprobe.exe", "qt.conf",
               "gstreamer/libgstqt6d3d11.dll", "gstreamer/libgstlibav.dll", "gstreamer/libgstd3d11.dll",
               "plugins/platforms/qwindows.dll", "qml/QtQuick/Controls", "qml/QtQuick/Layouts", "qml/QtQuick/Window",
               "libstdc++-6.dll", "libgcc_s_seh-1.dll", "libwinpthread-1.dll", "Qt6Quick.dll", "Qt6Svg.dll"])
for runtime in ["libstdc++-6.dll", "libgcc_s_seh-1.dll", "libwinpthread-1.dll"]:
    if (dest / runtime).read_bytes() != (prefix / "bin" / runtime).read_bytes():
        fail(f"{runtime} differs from the locked prefix copy")
check = subprocess.run([sys.executable, str(ROOT / "packaging/runtime_check.py"), "pe", str(dest)],
                       env=dict(os.environ, CLIPCUT_OBJDUMP=objdump))
if check.returncode:
    fail("PE dependency check failed (see errors above)")

licenses = prefix / "share/licenses"
if licenses.exists(): shutil.copytree(licenses, dest / "licenses", dirs_exist_ok=True)
copy(lock_path, dest / "dependencies.lock.json")
bundle_notices(ROOT, dest)
write_runtime_id(dest, ["*.dll", "*.exe", "gstreamer/*", "plugins/**/*", "qml/**/*"])
zip_path = dest.with_name(dest.name + ".zip")
zip_path.unlink(missing_ok=True)
with zipfile.ZipFile(zip_path, "w", zipfile.ZIP_DEFLATED, compresslevel=5) as archive:
    for p in sorted(dest.rglob("*")):
        if p.is_file(): archive.write(p, p.relative_to(dest.parent))
print(zip_path)
