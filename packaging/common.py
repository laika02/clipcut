"""Shared helpers for the ClipCut packaging scripts."""
import hashlib
import pathlib
import re
import shutil

ROOT = pathlib.Path(__file__).resolve().parents[1]


def project_version():
    """Release version (MAJOR.MINOR) from CMakeLists.txt project(VERSION ...)."""
    match = re.search(r"project\(\s*ClipCut\s+VERSION\s+(\d+)\.(\d+)", (ROOT / "CMakeLists.txt").read_text())
    if not match:
        raise SystemExit("Cannot read project VERSION from CMakeLists.txt")
    return f"{match.group(1)}.{match.group(2)}"


def artifact_name(platform):
    # Existing convention: ClipCut-<version>-<platform>-x64.{zip,tar.gz}
    return f"ClipCut-{project_version()}-{platform}-x64"


def fresh_stage(name):
    """A new, empty staging directory: no files from earlier packaging runs survive."""
    dest = ROOT / "dist" / name
    if dest.exists():
        shutil.rmtree(dest)
    dest.mkdir(parents=True)
    return dest


def copy(src, target):
    src = pathlib.Path(src)
    if not src.is_file():
        raise SystemExit(f"Required file is missing: {src}")
    target.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(src, target)


def write_runtime_id(dest, patterns):
    """Digest of the bundled runtime; ClipCut keys its GStreamer registry on it."""
    digest = hashlib.sha256()
    for path in sorted(p for pattern in patterns for p in dest.glob(pattern) if p.is_file()):
        digest.update(str(path.relative_to(dest)).replace("\\", "/").encode() + b"\0")
        digest.update(hashlib.sha256(path.read_bytes()).digest())
    runtime_id = digest.hexdigest()
    (dest / "runtime-id").write_text(runtime_id + "\n")
    return runtime_id


def require(dest, paths):
    missing = [p for p in paths if not (dest / p).exists()]
    if missing:
        raise SystemExit("Package is missing required components:\n  " + "\n  ".join(missing))


def sha256(path):
    return hashlib.sha256(pathlib.Path(path).read_bytes()).hexdigest()


def fetch_gst_source(project, version):
    """Python twin of fetch-gst-source.sh: checksum-verified upstream source tree."""
    import tarfile
    import urllib.request
    name = f"{project}-{version}.tar.xz"
    expected = None
    for line in (ROOT / "packaging/gstreamer-sources.lock").read_text().splitlines():
        fields = line.split()
        if len(fields) == 2 and not line.startswith("#") and fields[1] == name:
            expected = fields[0]
    if not expected:
        raise SystemExit(f"{name} has no checksum in packaging/gstreamer-sources.lock")
    cache = ROOT / ".deps/sources"
    cache.mkdir(parents=True, exist_ok=True)
    archive = cache / name
    if not archive.exists():
        partial = archive.with_suffix(".partial")
        with urllib.request.urlopen(f"https://gstreamer.freedesktop.org/src/{project}/{name}", timeout=120) as response:
            partial.write_bytes(response.read())
        partial.replace(archive)
    actual = sha256(archive)
    if actual != expected:
        archive.unlink()
        raise SystemExit(f"checksum mismatch for {name}: expected {expected}, got {actual}")
    source = cache / f"{project}-{version}"
    marker = source / ".clipcut-source-sha256"
    if not marker.exists() or marker.read_text().strip() != expected:
        if source.exists(): shutil.rmtree(source)
        with tarfile.open(archive) as tar:
            tar.extractall(cache, filter="data")
        marker.write_text(expected + "\n")
    return source
