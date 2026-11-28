# ClipCut 1.1

ClipCut is a desktop video editor for quickly cropping, trimming, and sharing a single recording. Remove sections from the middle of a clip, mute individual audio tracks, and export the result without re-encoding streams that can be copied.

ClipCut is written in C++20 and Qt Quick. It uses GStreamer for playback and FFmpeg for export. See [CHANGELOG.md](CHANGELOG.md) for what changed in each release.

## Run ClipCut

- **Windows 10 x64** — Extract the portable ZIP and run `clipcut.exe`. Keep the executable, DLLs, and runtime folders together. You can drop a recording onto the executable or its shortcut to open it. Preview uses Direct3D 11 and can fall back to software decoding.
- **Linux x64** — Extract the portable tarball and run `clipcut.sh` from any directory, or through a symlink. The bundle requires Wayland, targets Artix Linux, and uses the host's graphics drivers, Wayland compositor and audio service.

Both bundles include FFmpeg and ffprobe. To open a recording from the command line, pass its path to `clipcut.exe` or `./clipcut.sh`. To compile ClipCut yourself, see [Build from source](#build-from-source).

## Edit a recording

1. Open a video with **Ctrl+O**, drop it onto the window, or pick it from **▾** (recent recordings) next to **Open**. Hover the trim timeline to see the frame at that point.
2. Drag the crop edges or corners in the preview. Side edges adjust width, and top and bottom edges adjust height. Drag the trim handles on the timeline or press **I** and **O** at the playhead to set the start and end.
3. **Ctrl-drag on the main timeline** to remove a section and close the gap. **Ctrl-drag on an audio waveform** to silence part of that track while preserving its timing. Drag a region by its middle to move it or by an edge to resize it. Right-click a region or select it and press **Delete** to remove it. Overlapping or touching regions of the same kind merge on release, with mutes merging only within their own track.
4. Open **Export** with **Ctrl+E**. Review the output settings and enter a filename. ClipCut saves the output next to the source recording and asks before replacing an existing file.

Each audio track has a waveform, an inclusion toggle, a volume slider (0–200%, double-click to reset), solo preview, and extraction. A ⚠ beside a track name means the recording stores that track noticeably before or after the video. ClipCut keeps it aligned to the picture in preview and export. Track mutes apply to solo and mixed preview, edited extraction, and export. When offered a choice, use **Original track** to extract the source audio or **Edited track** to apply your edits. Export mixes selected tracks into one by default. Clear **Collapse selected audio into one track** to keep them separate.

Edits are held for the current session. Export the finished clip before closing it. Appearance settings and keyboard bindings persist across sessions.

## Export and compression

- **Frame accurate** is the default cut policy. ClipCut re-encodes streams when edits require it and copies eligible streams. A track mute can leave the video and other audio tracks eligible for copying.
- **Fast copy (snap to keyframes)** supports H.264 cuts. Review **Effective copy ranges** in the export dialog to see where the cuts will land.
- **Compress and re-encode** uses CPU-based, two-pass H.264 encoding with a default target of 20 MB. You can change the target size, reduce the dimensions, and cap frame rates above 30 fps at 30.
- **Ordinary export profile** in **Settings → Editing / export** lets you choose a CPU profile or a GPU profile if the encoder passes a trial encode.

Leave the filename blank to use the default, such as `recording_edited.mp4` or `recording_compressed.mp4`. The status bar shows progress and offers **Open folder** when the export succeeds. If an export fails, **Details** shows the error and every FFmpeg command that ran.

Frame-accurate exports run in one FFmpeg pass: each kept section is cut by timestamp and joined inside FFmpeg, and every audio track is cut to the exact length of the video written for its section. Before publishing an output, ClipCut checks that each audio stream starts and ends with the video. Exports write temporary files in the destination folder, so allow some free space there.

## Keyboard shortcuts

| Shortcut | Action |
| --- | --- |
| Space | Play or pause |
| Left / Right | Step one frame |
| Shift+Left / Shift+Right | Seek five seconds |
| I / O | Trim the start or end at the playhead |
| [ / ] | Mark a ripple delete's start or end |
| Ctrl+D | Add a ripple delete at the playhead |
| Alt+Left / Alt+Right | Select the previous or next ripple delete |
| Ctrl+Shift+M | Add a mute at the playhead on the active audio track |
| Ctrl+[ / Ctrl+] | Mark a mute's start or end |
| Delete | Remove the selected ripple delete or mute |
| Ctrl+Z / Ctrl+Shift+Z | Undo or redo |
| Ctrl+R / Ctrl+Shift+R | Reset crop / reset trim and ripple deletes |
| 1–9 / Ctrl+1–9 | Solo an audio track / toggle its inclusion |
| M | Preview the selected audio mix |
| = / − / F | Zoom in, zoom out, or fit the timeline |
| Alt+Shift+Up / Alt+Shift+Down | Give more space to the preview or audio area |
| Ctrl+O / Ctrl+E / Ctrl+, | Open, Export, or Settings |
| Ctrl+K | Open the searchable command palette |

In the editor, use **Tab** to reach controls and editing handles. Use the arrow keys to move a focused handle. Hold **Shift** to move by ten frames or ten crop pixels. To activate an audio track for the mute shortcuts, solo it or focus one of its controls. Change shortcuts under **Settings → Keyboard** or clear a binding to disable it.

In the file browser, press **Ctrl+F** or **/** to filter filenames in the current folder. **Tab** completes or cycles through matching names, and **Shift+Tab** cycles backward. **Ctrl+L** edits the location, **Alt+Up** opens the parent folder, and **Escape** clears the filter before closing the browser.

## Appearance

Use **Settings → Appearance** to switch between **Graphite · Alacritty / SwayFX** and **Dark Rose**, or adjust background and dialog opacity. Text, icons, waveforms, and video stay opaque. On Wayland, background blur depends on the compositor.

Use **Save as…** to export a palette as JSON or import your own theme. After editing the imported copy in the theme directory, choose **Reload**. Use [the Graphite theme](themes/graphite.json) as a template. Theme files use schema version `1`, a name, and a `colors` object with opaque `#RRGGBB` values. Optional settings include `fontFamily`, `backgroundOpacity`, and `popupOpacity`. Opacity values range from 0 to 1, and omitted color roles inherit the Dark Rose defaults.

The command-line option `--theme` accepts `graphite`, `dark-rose`, or a path to a JSON theme.

## Build from source

**Windows:** install [Python 3.14](https://www.python.org/downloads/), then double-click `build.cmd`, or run it in a terminal. It downloads the pinned toolchain, builds, tests, packages and checks the package. The result is `dist\ClipCut-<version>-windows-x64.zip`.

**Linux (Artix):** run `./build.sh`. On your own system it makes a personal build from your installed Qt, GStreamer and FFmpeg; it lists the `pacman` packages to install if any are missing. In the pinned release environment it makes the release package. The result is `dist/ClipCut-<version>-linux-x64.tar.gz`.

**Both, as a GitHub release:** push a tag, for example `git tag v1.1.0 && git push origin v1.1.0`. CI builds both packages in the pinned environments, tests each extracted package on its own platform, and publishes the release only if both pass. Pushing a `release/*` branch does the same without publishing; the packages appear on the Actions run.

The rest of this section explains what those steps do.

Release packages are built in pinned environments and accepted only after the extracted package passes the release gate on its own platform. See [Release packaging](#release-packaging).

### Tests without the full toolchain

The edit model and the exporter only need Qt Core and FFmpeg. The UI test only needs Qt Quick. Neither needs GStreamer, so they run on any development machine:

```sh
cmake -S . -B build-core -G Ninja -DCLIPCUT_CORE_ONLY=ON
cmake --build build-core && ctest --test-dir build-core --output-on-failure
```

- `core_test` covers the edit model and export planning.
- `export_test` generates recordings with awkward timing and runs about 30 real exports. The timing cases are offset video, audio longer than video, variable frame rate, and four tracks. The exports cover untouched, trim, multi-cut, fast copy, crop, mutes, volume, mix, extract and two-pass compression. Each frame's brightness encodes its number and each track beeps on whole seconds, so it checks the first frame, every beep's position and each track's length independently of the exporter.
- `ui_test` loads the real QML offscreen against stub backends and fails on any QML warning. Set `CLIPCUT_UI_SHOTS=<dir>` to save a screenshot of each dialog.

Format C++ with the repository's `.clang-format` and QML with Qt's `qmlformat -i`.

### Linux

The supported baseline is **Artix Linux x86_64**. `packaging/linux/environment.lock` pins one Artix archive snapshot, the base image digest and the version of every build and runtime package. ClipCut, Qt, GStreamer, the custom `libgstqml6.so` (Qt Quick sink `qml6glsink`) and `libgstlibav.so`, and FFmpeg all come from that one environment. Provision an Artix container or VM with `packaging/linux/provision.sh` (or build `packaging/linux/Containerfile`), then:

```sh
packaging/build-linux.sh          # checks the environment, builds plugins + app, runs ctest
./build/clipcut recording.mkv
```

`packaging/build-linux-deps.sh` builds the two plugins from the upstream GStreamer source whose version equals the runtime's. It verifies each archive against `packaging/gstreamer-sources.lock`. Its Meson build directories are keyed by `packaging/linux/fingerprint.sh`, so a Qt, GStreamer, FFmpeg, compiler or image change never reuses stale plugin binaries. For a quick development build outside the pinned environment, set `CLIPCUT_ALLOW_UNPINNED=1`. The runtime GStreamer version must still match the pinned source.

### Windows

Build natively on Windows with Python 3.14 (any Python 3 works if the `zstd` tool is on `PATH`):

```powershell
python packaging\build-windows.py
```

The script extracts the locked MSYS2 MINGW64 packages (`packaging/windows-dependencies.lock.json`, each SHA-256 checked) into `.deps/windows/mingw64`. It then compiles ClipCut and the Qt D3D11 sink (`qml6d3d11sink`, from the checksum-verified `gst-plugins-bad` matching the locked GStreamer) with that prefix's own gcc, CMake and Ninja, with `PATH` reduced to the prefix and System32. Code and bundled C++ runtime therefore come from the same locked packages. To pin more packages, use `python packaging/fetch_msys.py --add NAME[=VERSION] ...`.

Cross-building from Linux with `packaging/mingw-toolchain.cmake` still works for development. Its output cannot be released: the v0.1 release mixed a cross-built sink with the MSYS2 runtime, so `libgstqt6d3d11.dll` imported `__emutls_v._ZSt11__once_call` and `__emutls_v._ZSt15__once_callable`, which the bundled `libstdc++-6.dll` does not export. Windows then failed with ERROR_PROC_NOT_FOUND (127) and GStreamer blacklisted the sink. `package-windows.py` rejects such builds.

## Release packaging

| Step | Linux (in the pinned Artix environment) | Windows |
| --- | --- | --- |
| Build | `packaging/build-linux.sh` | `python packaging\build-windows.py` |
| Package | `python3 packaging/package-linux.py` | `python packaging\package-windows.py` |
| Validate | `packaging/linux/run-gate.sh dist/ClipCut-<ver>-linux-x64.tar.gz --out gate-linux [--silent-audio]` | `python packaging\validate-package.py dist\ClipCut-<ver>-windows-x64.zip --out gate-windows [--silent-audio]` |

Packaging always starts from an empty staging directory and fails unless:

- every required component is present: the plugin scanner, the Qt platform plugin, the QML imports, and both custom GStreamer plugins
- every dependency resolves inside the package or to a documented host platform library
- on Windows, every imported *symbol* is exported by the bundled DLL that provides it (`packaging/runtime_check.py`)
- on Linux, no bundled Qt or GStreamer library resolves from the host

Each package records a `runtime-id`. ClipCut keys its GStreamer registry on it, so an upgraded bundle rescans instead of reusing another build's registry.

The gate (`packaging/validate-package.py`) extracts the real archive into a path with spaces and runs it from an unrelated directory with a minimal environment and a fresh registry. It checks:

- the sink plugin loads, and the packaged scanner completes a fresh scan, even with conflicting development Qt/GStreamer paths injected
- the editor opens and instantiates the embedded Qt Quick video item
- a generated two-audio-track sample plays through the normal CLI, and frames reach the preview
- the packaged `theme_test`, `mute_test`, `core_test` and `export_test` pass, using the bundled FFmpeg
- a package with the sink removed exits nonzero and writes an actionable startup log

On Linux, `run-gate.sh` provides a headless Sway (Wayland/OpenGL) session from `tests/ui-sway.conf`. The report records the GL renderer, including when it is Mesa's software rasterizer. `.github/workflows/release.yml` runs both jobs from the same commit. Pull requests and `main` run the gates. A `v*` tag publishes a release only after both gates pass. Artifacts are named `ClipCut-<major.minor>-{linux,windows}-x64`, from `project(VERSION)` in `CMakeLists.txt`.

The Linux bundle uses the host's glibc, GPU drivers (GL/EGL/Vulkan dispatch), Wayland compositor and audio service (PipeWire or PulseAudio). `clipcut.sh` works from any directory and through symlinks. A packaged ClipCut ignores `QT_PLUGIN_PATH`, `QML_IMPORT_PATH` and the `GST_PLUGIN_*` variables of development installations. See the [runtime notices](packaging/THIRD-PARTY.md) for information about bundled dependencies.

## Diagnostics

Start a performance log under **Settings → Diagnostics**, or pass `--profile performance.jsonl` when launching ClipCut. The JSONL log records playback, seeks, resource use, encoder probes, and export stages. Run `--help` to see the available smoke-test and UI exercise options.

If ClipCut cannot start its preview, it exits with a nonzero code and appends the reason to a per-user startup log. The log covers the sink name, plugin directory, scanner, registry, and the plugin loader or QML error. Ordinary launches write nothing. The log is at `%LOCALAPPDATA%\ClipCut\ClipCut\startup.log` on Windows and `~/.local/share/ClipCut/ClipCut/startup.log` on Linux.

| Exit code | Meaning |
| --- | --- |
| 2 | Required video sink unavailable, invalid theme, or invalid arguments |
| 3 | Editor window failed to load |
| 7 | Embedded QML video item unavailable |
| 8 | `--startup-check` failed or timed out |
| 9 | `--probe-runtime` found a problem |

`--probe-runtime` reports where every required GStreamer element loads from. `--startup-check` opens the editor, waits for the embedded video item, and exits.
