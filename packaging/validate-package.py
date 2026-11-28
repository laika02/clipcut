#!/usr/bin/env python3
"""Release gate: validate an extracted ClipCut package on its own platform.

Runs the real distributable (not the build tree) from outside its directory,
with development paths removed, a fresh GStreamer registry and a path that
contains spaces:

  1. required libraries, plugins, scanner and QML files are present
  2. static dependency check (PE symbols / ELF closure) when the tool exists
  3. --probe-runtime: the sink plugin and its dependencies load, the packaged
     scanner completes a fresh scan, every element comes from the bundle, even
     with conflicting development Qt/GStreamer paths in the environment
  4. --startup-check: the editor window appears and the platform's embedded
     Qt Quick video item is instantiated; exit code 0
  5. playback: a generated multi-audio-track sample (packaged FFmpeg) opens via
     the normal CLI, playback advances, decoded frames reach the preview, and
     the preview screenshot contains real video content
  6. the packaged tests (theme, mutes, core, export) against the packaged runtime and FFmpeg
  7. with the required sink removed: nonzero exit and an actionable startup log

Linux needs a Wayland/OpenGL session (packaging/linux/run-gate.sh provides a
headless Sway one); Windows needs a real desktop session. A loader-only probe
is never accepted in place of steps 4 and 5.

Usage: validate-package.py ARCHIVE [--out DIR] [--silent-audio]
"""
import argparse
import json
import os
import pathlib
import platform
import re
import shutil
import struct
import subprocess
import sys
import tarfile
import tempfile
import time
import zipfile
import zlib

HERE = pathlib.Path(__file__).resolve().parent
WINDOWS = os.name == "nt"
EXE = ".exe" if WINDOWS else ""
SINK = "qml6d3d11sink" if WINDOWS else "qml6glsink"
SINK_FILE = "gstreamer/libgstqt6d3d11.dll" if WINDOWS else "gstreamer/libgstqml6.so"
REQUIRED = {
    "windows": ["clipcut.exe", "gst-plugin-scanner.exe", "ffmpeg.exe", "qt.conf", "runtime-id", SINK_FILE,
                "gstreamer/libgstlibav.dll", "gstreamer/libgstd3d11.dll", "gstreamer/libgstplayback.dll",
                "plugins/platforms/qwindows.dll", "Qt6Core.dll", "Qt6Quick.dll", "Qt6Svg.dll", "libstdc++-6.dll",
                "qml/QtQuick/Controls", "qml/QtQuick/Layouts", "theme_test.exe", "mute_test.exe", "core_test.exe", "export_test.exe"],
    "linux": ["clipcut", "clipcut.sh", "gst-plugin-scanner", "ffmpeg", "qt.conf", "runtime-id", SINK_FILE,
              "gstreamer/libgstlibav.so", "gstreamer/libgstopengl.so", "gstreamer/libgstplayback.so",
              "plugins/wayland-shell-integration/libxdg-shell.so", "lib/libQt6Core.so.6", "lib/libQt6Quick.so.6",
              "lib/libgstreamer-1.0.so.0", "qml/QtQuick/Controls", "qml/QtQuick/Layouts", "theme_test", "mute_test", "core_test", "export_test"],
}
SOFTWARE_RENDERERS = re.compile(r"llvmpipe|softpipe|swrast|Basic Render Driver|WARP", re.I)


class Gate:
    def __init__(self, out):
        self.out, self.results, self.failed = out, [], False

    def record(self, name, ok, detail=""):
        self.results.append({"check": name, "ok": bool(ok), "detail": detail})
        self.failed |= not ok
        print(f"[{'PASS' if ok else 'FAIL'}] {name}" + (f": {detail}" if detail else ""), flush=True)
        return ok


def extract(archive, into):
    if archive.name.endswith(".zip"):
        with zipfile.ZipFile(archive) as z: z.extractall(into)
    else:
        with tarfile.open(archive) as t: t.extractall(into, filter="tar")
    roots = [p for p in into.iterdir() if p.is_dir()]
    if len(roots) != 1: raise SystemExit("archive must contain exactly one top-level directory")
    return roots[0]


def minimal_env(work, name):
    """Only what a user session provides; no Qt/GStreamer/loader variables."""
    home = work / f"{name} home"
    env = {"QT_FORCE_STDERR_LOGGING": "1", "LANG": "C.UTF-8"}
    if WINDOWS:
        system = os.environ.get("SystemRoot", r"C:\Windows")
        for key in ["SystemRoot", "SystemDrive", "windir", "ComSpec", "PATHEXT", "NUMBER_OF_PROCESSORS",
                    "PROCESSOR_ARCHITECTURE", "USERNAME", "USERDOMAIN"]:
            if key in os.environ: env[key] = os.environ[key]
        env.update({"PATH": os.pathsep.join([system + r"\System32", system]),
                    "USERPROFILE": str(home), "LOCALAPPDATA": str(home / "AppData/Local"),
                    "APPDATA": str(home / "AppData/Roaming"), "TEMP": str(home / "Temp"), "TMP": str(home / "Temp")})
        (home / "Temp").mkdir(parents=True, exist_ok=True)
    else:
        for key in ["XDG_RUNTIME_DIR", "WAYLAND_DISPLAY", "XDG_SESSION_TYPE", "DBUS_SESSION_BUS_ADDRESS",
                    "PIPEWIRE_RUNTIME_DIR", "PULSE_SERVER"]:
            if key in os.environ: env[key] = os.environ[key]
        env.update({"PATH": "/usr/bin:/bin", "HOME": str(home), "XDG_CACHE_HOME": str(home / ".cache"),
                    "XDG_DATA_HOME": str(home / ".local/share"), "XDG_CONFIG_HOME": str(home / ".config"),
                    "XDG_STATE_HOME": str(home / ".local/state")})
    home.mkdir(parents=True, exist_ok=True)
    return env


def hostile(env):
    """Conflicting development installation paths the package must ignore."""
    env = dict(env)
    if WINDOWS:
        env.update({"QT_PLUGIN_PATH": r"C:\msys64\mingw64\share\qt6\plugins", "QML_IMPORT_PATH": r"C:\msys64\mingw64\share\qt6\qml",
                    "GST_PLUGIN_PATH_1_0": r"C:\msys64\mingw64\lib\gstreamer-1.0",
                    "GST_PLUGIN_SYSTEM_PATH_1_0": r"C:\msys64\mingw64\lib\gstreamer-1.0"})
    else:
        env.update({"QT_PLUGIN_PATH": "/usr/lib/qt6/plugins", "QML_IMPORT_PATH": "/usr/lib/qt6/qml",
                    "QML2_IMPORT_PATH": "/usr/lib/qt6/qml", "GST_PLUGIN_PATH_1_0": "/usr/lib/gstreamer-1.0",
                    "GST_PLUGIN_SYSTEM_PATH_1_0": "/usr/lib/gstreamer-1.0", "GST_PLUGIN_SCANNER_1_0": "/usr/lib/gstreamer-1.0/gst-plugin-scanner",
                    "LD_LIBRARY_PATH": "/usr/lib"})
    return env


def run(command, env, cwd, timeout, log):
    started = time.time()
    try:
        result = subprocess.run([str(c) for c in command], env=env, cwd=cwd, capture_output=True, text=True,
                                errors="replace", timeout=timeout)
        code, output = result.returncode, result.stdout + result.stderr
    except subprocess.TimeoutExpired as error:
        code, output = "timeout", (error.stdout or b"").decode(errors="replace") + (error.stderr or b"").decode(errors="replace")
    log.write_text(f"$ {' '.join(map(str, command))}\nexit: {code} ({time.time() - started:.1f}s)\n\n{output}", encoding="utf-8")
    return code, output


def png_unique_colors(path):
    """Distinct colours in a non-interlaced 8-bit RGB/RGBA PNG (as saved by Qt)."""
    data = pathlib.Path(path).read_bytes()
    if data[:8] != b"\x89PNG\r\n\x1a\n": raise ValueError("not a PNG")
    pos, idat, width = 8, b"", 0
    while pos < len(data):
        length, kind = struct.unpack(">I4s", data[pos:pos + 8])
        chunk = data[pos + 8:pos + 8 + length]
        if kind == b"IHDR":
            width, height, depth, colour, _, _, interlace = struct.unpack(">IIBBBBB", chunk)
            if depth != 8 or colour not in (2, 6) or interlace: raise ValueError("unsupported PNG layout")
            bpp = 3 if colour == 2 else 4
        elif kind == b"IDAT":
            idat += chunk
        pos += 12 + length
    raw, stride, previous, colours = zlib.decompress(idat), width * bpp, bytearray(width * bpp), set()
    for row in range(height):
        start = row * (stride + 1)
        kind, line = raw[start], bytearray(raw[start + 1:start + 1 + stride])
        for i in range(stride):
            left = line[i - bpp] if i >= bpp else 0
            up, corner = previous[i], previous[i - bpp] if i >= bpp else 0
            if kind == 1: line[i] = (line[i] + left) & 255
            elif kind == 2: line[i] = (line[i] + up) & 255
            elif kind == 3: line[i] = (line[i] + (left + up) // 2) & 255
            elif kind == 4:
                p = left + up - corner
                pa, pb, pc = abs(p - left), abs(p - up), abs(p - corner)
                line[i] = (line[i] + (left if pa <= pb and pa <= pc else up if pb <= pc else corner)) & 255
        previous = line
        if row % 2 == 0:
            colours.update(bytes(line[i:i + 3]) for i in range(0, stride, bpp * 2))
    return len(colours)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("archive", type=pathlib.Path)
    parser.add_argument("--out", type=pathlib.Path, default=pathlib.Path("gate-results"))
    parser.add_argument("--silent-audio", action="store_true", help="no audio device: use ClipCut's silent audio mode")
    parser.add_argument("--keep", action="store_true", help="keep the extracted work directory")
    args = parser.parse_args()
    archive = args.archive.resolve()
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    gate = Gate(out)
    plat = "windows" if WINDOWS else "linux"
    expected = "windows" if archive.name.endswith(".zip") else "linux"
    if plat != expected: raise SystemExit(f"{archive.name} must be validated on {expected}")
    work = pathlib.Path(tempfile.mkdtemp(prefix="clipcut gate "))
    try:
        package = extract(archive, work / "extracted package")
        elsewhere = work / "unrelated cwd"
        elsewhere.mkdir()
        exe = package / ("clipcut.exe" if WINDOWS else "clipcut.sh")
        print(f"package: {package}\nrunning from: {elsewhere}", flush=True)

        # 1. Required files.
        missing = [p for p in REQUIRED[plat] if not (package / p).exists()]
        gate.record("required components", not missing, ", ".join(missing))

        # 2. Static dependency check.
        tool = (os.environ.get("CLIPCUT_OBJDUMP") or shutil.which("x86_64-w64-mingw32-objdump") or shutil.which("objdump")) if WINDOWS else shutil.which("ldd")
        if tool:
            code, output = run([sys.executable, HERE / "runtime_check.py", "pe" if WINDOWS else "elf", package],
                               dict(os.environ), elsewhere, 900, out / "dependency-check.log")
            gate.record("static dependency check", code == 0, output.strip().splitlines()[-1] if output.strip() else "")
        else:
            gate.record("static dependency check (skipped: no objdump; runtime probe covers loading)", True)

        # 3. Runtime probe with a fresh registry and conflicting development paths.
        env = hostile(minimal_env(work, "probe"))
        env.update({"GST_DEBUG": "GST_PLUGIN_LOADING:6", "GST_DEBUG_NO_COLOR": "1",
                    "GST_DEBUG_FILE": str(out / "gst-plugin-loading.log")})
        code, output = run([exe, "--probe-runtime"], env, elsewhere, 300, out / "probe.log")
        gate.record("runtime probe (sink loads, elements from bundle, dev paths ignored)", code == 0 and "PROBE OK" in output,
                    f"exit {code}")
        loading = (out / "gst-plugin-loading.log").read_text(errors="replace") if (out / "gst-plugin-loading.log").exists() else ""
        scanner = str(package / ("gst-plugin-scanner.exe" if WINDOWS else "gst-plugin-scanner"))
        # The app reports the scanner it configured; the debug log must show that helper ran.
        # Linux: the child reopens GST_DEBUG_FILE and overwrites the parent's lines, so the
        # evidence is the child's own lines loading bundled plugins. Windows: the child logs
        # nothing there; the parent's spawn line names the helper and the version handshake
        # proves it started and answered.
        bundled = str(package / "gstreamer")
        lines = loading.splitlines()
        child = "Plugin scanner child running" in loading and any(
            "Plugin scanner loading file" in line and bundled in line for line in lines)
        parent = any("Trying to spawn gst-plugin-scanner helper" in line and scanner in line for line in lines) and (
            "Got version packet from client" in loading or "Got VERSION 3 from child" in loading)
        spawned = f"scanner: {scanner}" in output and (child or parent)
        broken = "Spawning gst-plugin-scanner helper failed" in loading or "No gst-plugin-scanner available" in loading
        gate.record("packaged scanner completed a fresh scan", spawned and not broken and "registry:" in output and "(written)" in output,
                    "scanner spawned from package" if spawned else "packaged scanner was not used")
        sink_line = re.search(rf"^element {SINK}: (.+)$", output, re.M)
        gate.record(f"GStreamer discovers {SINK} in the bundle", bool(sink_line) and "PROBE OK" in output,
                    sink_line.group(1) if sink_line else "not found")

        # 4. Editor startup without input.
        env = minimal_env(work, "startup")
        env["QSG_INFO"] = "1"
        code, output = run([exe, "--startup-check"], env, elsewhere, 120, out / "startup.log")
        renderer = re.search(r"(GL_RENDERER:?\s*.+|Adapter \d+: '[^']+'.*|Graphics API:?.+)", output)
        gate.record("editor opens with embedded video item, exits 0", code == 0 and "STARTUP OK" in output, f"exit {code}")
        if renderer:
            detail = renderer.group(1).strip()
            gate.record("graphics renderer recorded", True, detail + (" (software rasterizer)" if SOFTWARE_RENDERERS.search(detail) else ""))

        # 5. Generated multi-audio-track sample through the normal CLI.
        media = work / "sample media"
        media.mkdir()
        sample = media / "gate sample.mkv"
        ffmpeg = package / f"ffmpeg{EXE}"
        code, _ = run([ffmpeg, "-hide_banner", "-y", "-f", "lavfi", "-i", "testsrc2=size=640x360:rate=30:duration=5",
                       "-f", "lavfi", "-i", "sine=frequency=440:duration=5", "-f", "lavfi", "-i", "sine=frequency=660:duration=5",
                       "-map", "0:v", "-map", "1:a", "-map", "2:a", "-c:v", "libx264", "-pix_fmt", "yuv420p", "-g", "30",
                       "-c:a", "aac", sample], minimal_env(work, "ffmpeg"), elsewhere, 300, out / "sample-ffmpeg.log")
        gate.record("packaged FFmpeg generated a two-audio-track sample", code == 0 and sample.exists())
        env = minimal_env(work, "playback")
        if args.silent_audio: env["CLIPCUT_SILENT"] = "1"
        shot = out / f"preview-{plat}.png"
        code, output = run([exe, sample, "--smoke-seconds", "4", "--screenshot", shot], env, elsewhere, 180, out / "playback.log")
        smoke = re.search(r"SMOKE\s+([\d.]+)\s+([\d.]+)\s+([\d.]+)", output)
        position, presented, duration = (float(v) for v in smoke.groups()) if smoke else (0, 0, 0)
        gate.record("sample plays: position advances, frames reach the preview",
                    code == 0 and position > 1.0 and presented > 1.0 and duration > 4.5,
                    f"exit {code}, position {position:.2f}s, presented frame {presented:.2f}s, duration {duration:.2f}s")
        tracks = len(re.findall(r"Audio identity", output))
        gate.record("both audio tracks were routed", tracks >= 2, f"{tracks} audio branches")
        try:
            colours = png_unique_colors(shot)
            gate.record("preview screenshot shows decoded video", colours > 1500, f"{colours} distinct colours in {shot.name}")
        except (OSError, ValueError) as error:
            gate.record("preview screenshot shows decoded video", False, str(error))

        # 6. Packaged unit tests against the packaged runtime.
        env = minimal_env(work, "tests")
        registry = work / "tests registry.bin"
        env.update({"GST_PLUGIN_SYSTEM_PATH_1_0": str(package / "gstreamer"), "GST_PLUGIN_PATH_1_0": "",
                    "GST_PLUGIN_SCANNER_1_0": scanner, "GST_REGISTRY_1_0": str(registry)})
        if not WINDOWS: env["LD_LIBRARY_PATH"] = str(package / "lib")
        else: env["QT_QPA_PLATFORM"] = "windows"
        # export_test generates recordings and runs ~30 real exports with the bundled FFmpeg.
        for test, limit in [("theme_test", 300), ("mute_test", 300), ("core_test", 120), ("export_test", 1800)]:
            code, output = run([package / f"{test}{EXE}"], env, elsewhere, limit, out / f"{test}.log")
            gate.record(f"packaged {test}", code == 0, f"exit {code}")

        # 7. Missing required sink: nonzero exit and an actionable startup log.
        broken_pkg = work / "package without sink"
        shutil.copytree(package, broken_pkg, symlinks=True)
        (broken_pkg / SINK_FILE).unlink()
        env = minimal_env(work, "missing sink")
        code, output = run([broken_pkg / exe.name, "--startup-check"], env, elsewhere, 120, out / "missing-sink.log")
        log_path = re.search(r"Startup log: (.+)", output)
        log_text = pathlib.Path(log_path.group(1).strip()).read_text(errors="replace") if log_path and pathlib.Path(log_path.group(1).strip()).exists() else ""
        if log_text: (out / "missing-sink-startup.log").write_text(log_text, encoding="utf-8")
        actionable = all(token in log_text for token in [SINK, "Plugin directory:", "Plugin scanner:", "Registry:", "MISSING"])
        gate.record("missing sink: nonzero exit", code not in (0, "timeout"), f"exit {code}")
        gate.record("missing sink: actionable per-user startup log", actionable, log_path.group(1).strip() if log_path else "no log path reported")
    finally:
        report = {"archive": archive.name, "platform": platform.platform(), "passed": not gate.failed, "checks": gate.results}
        (out / "gate-report.json").write_text(json.dumps(report, indent=2) + "\n")
        if args.keep: print("work directory kept:", work)
        else: shutil.rmtree(work, ignore_errors=True)
    print("GATE " + ("PASSED" if not gate.failed else "FAILED"), flush=True)
    return 1 if gate.failed else 0


if __name__ == "__main__":
    sys.exit(main())
