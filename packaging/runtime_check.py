#!/usr/bin/env python3
"""Dependency checks for an assembled ClipCut runtime directory.

PE (Windows): every imported DLL must be bundled or a Windows system DLL, and
every imported *symbol* must be exported by the bundled DLL that provides it.
The symbol check catches toolchain/runtime mixes such as the v0.1 failure, where
libgstqt6d3d11.dll imported __emutls_v._ZSt11__once_call from a libstdc++-6.dll
that did not export it (ERROR_PROC_NOT_FOUND, plugin blacklisted).

ELF (Linux): dependencies are resolved with the same library path the launcher
uses (bundle lib/ first). Nothing may be "not found", only documented host
platform libraries may resolve outside the bundle, and bundled Qt/GStreamer
libraries must never resolve from the host.

Usage: runtime_check.py {pe,elf} DIRECTORY
"""
import os
import pathlib
import re
import shutil
import subprocess
import sys

# Windows system DLLs that a portable package must not ship.
WINDOWS_SYSTEM = {
    "advapi32", "authz", "avicap32", "avrt", "bcrypt", "bcryptprimitives", "cfgmgr32", "comctl32", "comdlg32",
    "crypt32", "d2d1", "d3d11", "d3d12", "d3d9", "d3dcompiler_47", "dcomp", "dnsapi", "dwmapi", "dwrite", "dxgi",
    "dxva2", "gdi32", "gdiplus", "hid", "imm32", "iphlpapi", "kernel32", "kernelbase", "mf", "mfplat",
    "mfreadwrite", "mmdevapi", "mpr", "msimg32", "msvcrt", "ncrypt", "netapi32", "normaliz", "ntdll", "ole32",
    "oleaut32", "opengl32", "powrprof", "propsys", "psapi", "rpcrt4", "secur32", "setupapi", "shcore", "shell32",
    "shlwapi", "ucrtbase", "user32", "userenv", "usp10", "uxtheme", "version", "winhttp", "wininet", "winmm",
    "winspool.drv", "wldap32", "ws2_32", "wsock32", "wtsapi32", "xinput1_4", "dbghelp", "evr", "ksuser",
    "mfuuid", "runtimeobject", "windowscodecs", "dxcore",
}

# Host platform libraries a Linux bundle intentionally takes from the system:
# C runtime/loader, GPU drivers and their GL/EGL/Vulkan dispatch, the Wayland
# client protocol libraries (compositor contract) and the audio service clients.
ELF_HOST = re.compile(
    r"^(ld-linux.*|libc|libm|libdl|libpthread|librt|libresolv|libutil|libanl|libmvec|"
    r"libGL|libGLX.*|libEGL.*|libGLdispatch|libOpenGL|libgbm|libdrm.*|libvulkan|"
    r"libwayland-(client|cursor|egl|server)|"
    r"libpipewire-0\.3|libpulse.*|libasound|libjack|"
    r"libva|libva-drm|libva-wayland|libva-x11|libvdpau)\.so(\..*)?$")
# Libraries that must come from the bundle (never the host).
ELF_BUNDLED = re.compile(r"^lib(Qt6|gst|ffi|glib-2\.0|gobject-2\.0|gmodule-2\.0|gio-2\.0|av|sw|orc)")


def pe_tables(path, objdump):
    text = subprocess.run([objdump, "-p", str(path)], check=True, capture_output=True, text=True).stdout
    imports, exports, current, in_exports = {}, set(), None, False
    for line in text.splitlines():
        if line.startswith("[Ordinal/Name Pointer] Table"):
            in_exports = True
            continue
        if in_exports:
            match = re.match(r"\s*\[\s*\d+\]\s+(?:\+base\[\s*\d+\]\s+)?[0-9a-fA-F]+\s+(\S+)", line)
            if match:
                exports.add(match.group(1))
                continue
            if line.strip() and not line.strip().startswith("Ordinal"):
                in_exports = False
        match = re.match(r"\s*DLL Name: (\S+)", line)
        if match:
            current = match.group(1)
            imports[current] = set()
            continue
        if current:
            match = re.match(r"\s*[0-9a-fA-F]{8,16}\s+(?:<none>|\d+)\s+[0-9a-fA-F]+\s+(\S+)", line)
            if match:
                imports[current].add(match.group(1))
            elif not line.strip():
                current = None
    return imports, exports


def check_pe(root):
    objdump = os.environ.get("CLIPCUT_OBJDUMP") or shutil.which("x86_64-w64-mingw32-objdump") or shutil.which("objdump")
    if not objdump:
        sys.exit("objdump is required")
    modules = [p for p in root.rglob("*") if p.suffix.lower() in (".dll", ".exe") and p.is_file()]
    top = {p.name.lower(): p for p in root.iterdir() if p.suffix.lower() == ".dll"}
    tables, errors = {}, []
    def table(path):
        if path not in tables: tables[path] = pe_tables(path, objdump)
        return tables[path]
    for module in modules:
        imports, _ = table(module)
        for dll, symbols in imports.items():
            name = dll.lower()
            # Load order for the app, plugins and QML modules: the module's own
            # directory, then the application directory, then System32.
            provider = next((p for p in [module.parent / dll, *[q for q in module.parent.iterdir() if q.name.lower() == name]] if p.is_file()), None) or top.get(name)
            if provider is None:
                stem = name[:-4] if name.endswith(".dll") else name
                if stem in WINDOWS_SYSTEM or name in WINDOWS_SYSTEM or name.startswith(("api-ms-win-", "ext-ms-")):
                    continue
                errors.append(f"{module.relative_to(root)}: imports {dll}, which is neither bundled nor a Windows system DLL")
                continue
            _, exported = table(provider)
            missing = sorted(symbols - exported)
            if missing:
                errors.append(f"{module.relative_to(root)}: {provider.name} does not export " + ", ".join(missing[:8]) +
                              (f" (+{len(missing) - 8} more)" if len(missing) > 8 else ""))
    return modules, errors


def is_elf(path):
    try:
        with open(path, "rb") as handle:
            return handle.read(4) == b"\x7fELF"
    except OSError:
        return False


def check_elf(root):
    env = dict(os.environ)
    # Same search order the launcher/app sets for the scanner and children.
    env["LD_LIBRARY_PATH"] = str(root / "lib")
    modules = [p for p in root.rglob("*") if p.is_file() and not p.is_symlink() and is_elf(p)]
    errors = []
    for module in modules:
        result = subprocess.run(["ldd", "-r", str(module)], env=env, capture_output=True, text=True)
        for line in (result.stdout + result.stderr).splitlines():
            line = line.strip()
            if "not found" in line:
                errors.append(f"{module.relative_to(root)}: unresolved {line}")
                continue
            if line.startswith("undefined symbol:"):
                # Qt plugins legitimately leave symbols for the host executable only
                # when the executable exports them; ClipCut does not, so report all.
                errors.append(f"{module.relative_to(root)}: {line}")
                continue
            # "name => /path (0x...)": the path may contain spaces.
            match = re.match(r"(\S+) => (/.*?) \(0x[0-9a-f]+\)$", line)
            if not match:
                continue
            # glibc >= 2.42 prints the loader by path (/lib64/ld-linux-x86-64.so.2 => ...).
            name, resolved = pathlib.PurePosixPath(match.group(1)).name, pathlib.Path(match.group(2))
            inside = root in resolved.resolve().parents
            if inside:
                continue
            if ELF_BUNDLED.match(name):
                errors.append(f"{module.relative_to(root)}: {name} resolves from the host ({resolved}); it must be bundled")
            elif not ELF_HOST.match(name):
                errors.append(f"{module.relative_to(root)}: {name} resolves from the host ({resolved}) "
                              "but is not a documented host platform library")
    return modules, errors


def main():
    if len(sys.argv) != 3 or sys.argv[1] not in ("pe", "elf"):
        sys.exit(__doc__)
    root = pathlib.Path(sys.argv[2]).resolve()
    modules, errors = (check_pe if sys.argv[1] == "pe" else check_elf)(root)
    for error in errors:
        print("ERROR:", error)
    print(f"checked {len(modules)} modules: {'FAILED' if errors else 'ok'}")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
