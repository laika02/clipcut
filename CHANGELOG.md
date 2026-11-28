# Changelog

## 1.1.0

### Export
- **Fixed:** exports from recordings whose audio and video start or end at different times no longer get audio-only sections at the start or end. This affected MKV most: the timeline ran to the end of the longest stream. The timeline now ends with the last video frame.
- **Fixed:** fast-copy sections no longer start early. FFmpeg's seek could land on an earlier keyframe, up to a whole keyframe interval early in MKV. Sections are now selected frame-exactly.
- **Fixed:** multi-section fast copy no longer inserts a gap at each cut.
- **Fixed:** an untrimmed export with re-encoded audio no longer starts out of sync when the recording's video begins after its audio.
- Frame-accurate exports run in one FFmpeg pass instead of separate encodes per section followed by joins. They are faster, write far fewer temporary files and remove the joins where timing errors came from. Memory stays flat however many sections you keep.
- Each section's audio is cut to the exact length of the video written for it.
- The final check compares every stream's real start and end, not only the total length. A misaligned output is never published.
- A failed export's **Details** lists every FFmpeg command that ran.

### Editing and preview
- Per-track volume (0–200%), applied in preview and export, with undo.
- Preview, timeline, mutes and export share one timeline that starts at the first video frame. Recordings whose audio starts before the video no longer preview slightly out of step.
- A ⚠ marks audio tracks the recording stores out of step with the video.
- Frame previews when hovering the trim timeline.
- Recent recordings: the **▾** menu next to **Open** and the empty start screen.
- Drag and drop a recording onto the window.
- Opening a clip decodes its audio once for all tracks, not once per track. The frame index no longer gives up on long recordings after 3 minutes.
- Analysis is cached, so reopening a recording is instant.
- Window snapping with Win+Arrow on Windows. Enter activates the focused button. Seek stalls recover automatically. Playback reaches the trim end.

### Project
- One version number (CMake `project(VERSION)`) used by the app, the logs, the window and package names.
- New `core_test`, `export_test` and `ui_test`. These build without GStreamer via `-DCLIPCUT_CORE_ONLY=ON`. Both release gates run the core and export tests from the extracted package.
- The QML is split into components and formatted with `qmlformat`. There is now a `.clang-format`.
- Reproducible, gated Windows and Linux packaging (see README → Release packaging).
