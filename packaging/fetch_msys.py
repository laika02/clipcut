#!/usr/bin/env python3
"""Fetch the pinned, project-local MSYS2 MINGW64 prefix (runtime and native toolchain); never installs globally.

Every package comes from packaging/windows-dependencies.lock.json and is checked against its SHA-256.
"""
import argparse
import concurrent.futures
import hashlib
import io
import json
from pathlib import Path
import shutil
import subprocess
import tarfile
import urllib.request

ROOT = Path(__file__).resolve().parents[1]
BASE = "https://repo.msys2.org/mingw/mingw64/"
CACHE = ROOT / ".deps/downloads"
PREFIX = ROOT / ".deps/windows"
CACHE.mkdir(parents=True, exist_ok=True)
PREFIX.mkdir(parents=True, exist_ok=True)

def fetch(url, dest):
    if not dest.exists():
        temp = dest.with_suffix(dest.suffix + ".partial")
        with urllib.request.urlopen(url, timeout=90) as response, temp.open("wb") as output:
            while chunk := response.read(1024 * 1024):
                output.write(chunk)
        temp.replace(dest)
    return dest

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--add", nargs="+", metavar="PACKAGE",
                    help="Pin additional packages (without the mingw-w64-x86_64- prefix, optionally NAME=VERSION for an "
                         "archived version) and their dependencies into the lock. Already-locked packages keep "
                         "their pinned versions.")
args = parser.parse_args()

# Runtime packages plus the native toolchain that builds the app and the Qt D3D11 sink.
# Building with this same prefix keeps libstdc++/libgcc/winpthread ABI-identical to
# what is bundled (mixing toolchains caused the v0.1 ERROR_PROC_NOT_FOUND failure).
RUNTIME = ["qt6-base", "qt6-declarative", "qt6-shadertools", "qt6-svg", "gstreamer", "gst-plugins-base",
           "gst-plugins-good", "gst-plugins-bad", "gst-libav", "ffmpeg"]
TOOLCHAIN = ["gcc", "binutils", "crt", "headers", "winpthreads", "cmake", "ninja", "pkgconf"]

def read_db():
    db = fetch(BASE + "mingw64.db", CACHE / "mingw64.db")
    raw = unzstd(db.read_bytes(), db.name)  # the repo database is zstd, no longer gzip
    found = {}
    with tarfile.open(fileobj=io.BytesIO(raw)) as archive:
        for entry in archive:
            if entry.name.endswith("/desc"):
                fields = archive.extractfile(entry).read().decode().split("\n\n")
                fields = {block.splitlines()[0].strip("%"): block.splitlines()[1:] for block in fields if block.strip()}
                found[fields["NAME"][0]] = fields
    return found

def unzstd(raw, name):
    if raw[:4] != b"\x28\xb5\x2f\xfd": return raw
    try:
        from compression import zstd  # Python 3.14+
        return zstd.decompress(raw)
    except ImportError:
        pass
    if not shutil.which("zstd"): raise RuntimeError(f"Python 3.14+ or the zstd tool is required to read {name}")
    return subprocess.run(["zstd", "-dc"], input=raw, check=True, capture_output=True).stdout

def zstd_tar(path):
    return tarfile.open(fileobj=io.BytesIO(unzstd(path.read_bytes(), path.name)))

def exact_package(name, version):
    """Pin a specific archived version; its dependencies come from the package's own .PKGINFO."""
    filename = f"{name}-{version}-any.pkg.tar.zst"
    path = fetch(BASE + filename, CACHE / filename)
    with zstd_tar(path) as archive:
        info = archive.extractfile(".PKGINFO").read().decode()
    depends = [line.split(" = ", 1)[1] for line in info.splitlines() if line.startswith("depend = ")]
    # Archived versions are not in the live database: record the checksum of the file we
    # fetched (trust on first use), after which the lock pins it exactly.
    return {"FILENAME": [filename], "SHA256SUM": [hashlib.sha256(path.read_bytes()).hexdigest()], "DEPENDS": depends}

def resolve(names, available, keep):
    selected = set()
    keep = set(keep)
    def select(name):
        if "=" in name and not any(op in name for op in (">=", "<=")):
            base, version = name.split("=", 1)
            if base not in keep and base not in selected:
                available[base] = exact_package(base, version)
                selected.add(base)
                for dependency in available[base].get("DEPENDS", []): select(dependency)
                return
        name = name.split(">=")[0].split("<=")[0].split("=")[0].split(">")[0].split("<")[0]
        if name in selected: return
        if name in keep:
            selected.add(name); return  # pinned already; its closure was resolved when it was locked
        if name not in available:
            matches = [p for p, data in available.items() if name in [v.split("=")[0] for v in data.get("PROVIDES", [])]]
            matches = [m for m in matches if m in keep] or matches
            if not matches: raise RuntimeError("Unresolved dependency: " + name)
            name = matches[0]
            if name in selected or name in keep:
                selected.add(name); return
        selected.add(name)
        for dependency in available[name].get("DEPENDS", []): select(dependency)
    # Register every exact pin before expanding any dependency, so unversioned
    # dependencies of other packages (e.g. gcc -> crt) resolve to the pinned version.
    exact = {}
    for name in names:
        if "=" in name:
            base, version = name.split("=", 1)
            base = "mingw-w64-x86_64-" + base
            if base not in keep: exact[base] = available[base] = exact_package(base, version)
    keep = set(keep) | set(exact)
    for base, data in exact.items():
        selected.add(base)
        for dependency in data["DEPENDS"]: select(dependency)
    for name in names:
        if "=" not in name: select("mingw-w64-x86_64-" + name)
    return selected

lock_path = ROOT / "packaging/windows-dependencies.lock.json"
pinned = json.loads(lock_path.read_text()) if lock_path.exists() else {}
packages = {name: {"FILENAME": [data["file"]], "SHA256SUM": [data["sha256"]]} for name, data in pinned.items()}
if args.add or not pinned:
    available = read_db()
    wanted = args.add if args.add else RUNTIME + TOOLCHAIN
    added = resolve(wanted, available, set(pinned)) - set(pinned)
    for name in sorted(added):
        print("pinning", available[name]["FILENAME"][0], flush=True)
        packages[name] = available[name]
selected = set(packages)
stamp_path = PREFIX / "mingw64" / "clipcut-lock.sha256"
if not args.add and pinned and stamp_path.exists() and stamp_path.read_text().strip() == hashlib.sha256(
        json.dumps(dict(sorted(pinned.items())), sort_keys=True).encode()).hexdigest():
    print("Dependency prefix already matches the lock", flush=True)
    raise SystemExit(0)
print(f"Fetching {len(selected)} packages into {PREFIX}", flush=True)

def download(name):
    data = packages[name]
    filename = data["FILENAME"][0]
    path = fetch(BASE + filename, CACHE / filename)
    if hashlib.sha256(path.read_bytes()).hexdigest() != data["SHA256SUM"][0]:
        raise RuntimeError("Checksum mismatch: " + filename)
    print(filename, flush=True)
    return name, path

lock = {}
CACHE.mkdir(parents=True, exist_ok=True)
# Extract into a fresh staging prefix and swap it in, so files from previously
# locked versions can never mix with the pinned set.
staging = PREFIX / "mingw64.staging"
if staging.exists(): shutil.rmtree(staging)
staging.mkdir()
with concurrent.futures.ThreadPoolExecutor(max_workers=4) as pool:
    for name, path in pool.map(download, sorted(selected)):
        with zstd_tar(path) as archive:
            # Extract only the dependency prefix; pacman metadata is not installed.
            entries = [e for e in archive if e.name.startswith("mingw64/") and ".." not in Path(e.name).parts]
            archive.extractall(staging, members=entries, filter="data")
        lock[name] = {"file": path.name, "sha256": packages[name]["SHA256SUM"][0]}
lock = dict(sorted(lock.items()))
stamp = hashlib.sha256(json.dumps(lock, sort_keys=True).encode()).hexdigest()
(staging / "mingw64" / "clipcut-lock.sha256").write_text(stamp + "\n")
current = PREFIX / "mingw64"
if current.exists():
    # Only replace a prefix this script created; move anything else aside untouched.
    if (current / "clipcut-lock.sha256").exists(): shutil.rmtree(current)
    else: current.rename(PREFIX / "mingw64.unstamped")
(staging / "mingw64").rename(current)
staging.rmdir()
lock_path.write_text(json.dumps(lock, indent=2) + "\n")
print("Dependency prefix ready", flush=True)
