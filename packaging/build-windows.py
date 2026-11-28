#!/usr/bin/env python3
"""Native Windows build with the pinned MSYS2 MINGW64 prefix (run on Windows).

The compiler, CMake, Ninja and pkgconf all come from .deps/windows/mingw64,
which packaging/fetch_msys.py extracts from the checksum-locked packages. The
application, tests and the Qt D3D11 sink (from the verified gst-plugins-bad
source matching the locked GStreamer) are therefore compiled against exactly
the C++ runtime that gets bundled. PATH is reduced to the prefix and System32
so no other toolchain or runtime DLL can take part.

Usage: python packaging/build-windows.py [--build DIR] [--skip-fetch]
"""
import argparse
import os
import pathlib
import subprocess
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from common import ROOT, fetch_gst_source  # noqa: E402

if os.name != "nt":
    raise SystemExit("build-windows.py runs on Windows; it uses the prefix's native gcc.")
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--build", default=str(ROOT / "build-windows"))
parser.add_argument("--skip-fetch", action="store_true", help="reuse an already extracted, lock-stamped prefix")
args = parser.parse_args()
if not args.skip_fetch:
    subprocess.run([sys.executable, str(ROOT / "packaging/fetch_msys.py")], check=True)
prefix = ROOT / ".deps/windows/mingw64"
bin_dir = prefix / "bin"
version = next(line.split(":", 1)[1].strip() for line in (prefix / "lib/pkgconfig/gstreamer-1.0.pc").read_text().splitlines()
               if line.startswith("Version:"))
gst_bad = fetch_gst_source("gst-plugins-bad", version)
system = pathlib.Path(os.environ.get("SystemRoot", r"C:\Windows"))
env = {key: value for key, value in os.environ.items()
       if key.upper() in {"SYSTEMROOT", "SYSTEMDRIVE", "TEMP", "TMP", "USERPROFILE", "LOCALAPPDATA", "APPDATA",
                          "COMSPEC", "PATHEXT", "WINDIR", "NUMBER_OF_PROCESSORS", "PROCESSOR_ARCHITECTURE", "HOMEDRIVE", "HOMEPATH"}}
env.update({
    "PATH": os.pathsep.join([str(bin_dir), str(system / "System32"), str(system)]),
    "PKG_CONFIG_PATH": "",
    "PKG_CONFIG_LIBDIR": os.pathsep.join([str(prefix / "lib/pkgconfig"), str(prefix / "share/pkgconfig")]),
    "CC": str(bin_dir / "gcc.exe"),
    "CXX": str(bin_dir / "g++.exe"),
})
build = pathlib.Path(args.build)
cmake = str(bin_dir / "cmake.exe")
subprocess.run([cmake, "-S", str(ROOT), "-B", str(build), "-G", "Ninja",
                f"-DCMAKE_MAKE_PROGRAM={bin_dir / 'ninja.exe'}",
                f"-DCMAKE_PREFIX_PATH={prefix}",
                f"-DPKG_CONFIG_EXECUTABLE={bin_dir / 'pkg-config.exe'}",
                "-DCMAKE_BUILD_TYPE=RelWithDebInfo",
                f"-DCLIPCUT_GST_BAD_SOURCE={gst_bad}"], check=True, env=env)
subprocess.run([cmake, "--build", str(build), "--parallel"], check=True, env=env)
test_env = dict(env, QT_PLUGIN_PATH=str(prefix / "share/qt6/plugins"), QT_QPA_PLATFORM="offscreen",
                GST_PLUGIN_SYSTEM_PATH_1_0=str(prefix / "lib/gstreamer-1.0"))
tests = subprocess.run([str(bin_dir / "ctest.exe"), "--test-dir", str(build), "--output-on-failure"], env=test_env)
if tests.returncode:
    # A test that dies abnormally loses its buffered QtTest output: rerun the failed
    # ones directly, unbuffered and verbose, and report the raw exit status.
    failed = (build / "Testing/Temporary/LastTestsFailed.log")
    names = [line.split(":", 1)[1].strip() for line in failed.read_text().splitlines() if ":" in line] if failed.exists() else []
    executables = {"core": "core_test", "export": "export_test", "ui": "ui_test", "mutes": "mute_test", "themes": "theme_test"}
    for name in names:
        exe = build / (executables.get(name, name) + ".exe")
        print(f"== rerunning {exe.name} -v1", flush=True)
        log = build / f"{exe.stem}-rerun.txt"
        rerun = subprocess.run([str(exe), "-v1", "-o", f"{log},txt", "-o", "-,txt"], env=test_env, cwd=build)
        if log.exists(): print(log.read_text(errors="replace"), flush=True)
        print(f"== {exe.name} exit status {rerun.returncode} (0x{rerun.returncode & 0xFFFFFFFF:08X})", flush=True)
    raise SystemExit("build-windows: tests failed")
