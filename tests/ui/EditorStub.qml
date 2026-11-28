// Stand-in for the C++ Editor in the offscreen UI test: same properties, functions
// and signals as Editor.hpp, with a loaded three-track clip.
import QtQuick
QtObject {
    property var state: ({
        path: "/media/clips/session one.mkv", name: "session one.mkv", loaded: true, loading: false,
        duration: 125.5, fps: 60, width: 1920, height: 1080, sar: 1, rotation: 0, timeOffset: 0.1,
        cropX: 0, cropY: 0, cropW: 1920, cropH: 1080, trimStart: 2, trimEnd: 120,
        keptDuration: 110, deletes: [{index: 0, start: 30, end: 38, selected: true}], collapse: true,
        tracks: [
            {index: 0, title: "Game", codec: "aac", channels: 2, included: true, solo: false, wave: [0.1, 0.5, 0.3, 0.8, 0.2], mutes: [], modified: false, active: true, gain: 1, offset: 0},
            {index: 1, title: "Microphone", codec: "aac", channels: 1, included: true, solo: false, wave: [0.2, 0.1, 0.6], mutes: [{index: 0, start: 50, end: 55, selected: false}], modified: true, active: false, gain: 0.7, offset: 0.32},
            {index: 2, title: "Discord", codec: "opus", channels: 2, included: false, solo: false, wave: [], mutes: [], modified: false, active: false, gain: 1, offset: -0.2}
        ],
        dirty: true, modified: true, canUndo: true, canRedo: false, keyframesReady: true, frameIndexReady: true,
        exportState: "error", exportPath: "/media/clips/session one_edited.mp4",
        exportMessage: "Encode retained video: Conversion failed!",
        exportLog: "Encode retained video\n  ffmpeg -hide_banner -i \"session one.mkv\" out.mp4"
    })
    property var commands: [{id: "open", label: "Open recording", key: "Ctrl+O"}, {id: "play", label: "Play / pause", key: "Space"}, {id: "export", label: "Export", key: "Ctrl+E"}]
    property var profiles: [{id: "cpu-fast", label: "CPU · Fast"}, {id: "cpu-balanced", label: "CPU · Balanced"}]
    property string profile: "cpu-fast"
    property bool fastCopy: false
    property bool forceEncode: false
    property bool muteDragging: false
    property var recent: ["/media/clips/session one.mkv", "/media/clips/raid night.mp4"]
    property QtObject job: QtObject {
        property bool running: false
        property real progress: 0.4
        property string status: "Encode retained video"
        function cancel() {}
    }
    signal changed()
    onStateChanged: changed()
    signal request(string action)
    signal notice(string message)
    signal muteDragFinished(int track, int part)
    function open(url) {} function dispatch(id) {} function beginGesture() {} function endGesture() {}
    function trim(a, b) {} function crop(x, y, w, h) {} function setDelete(i, a, b) {} function addDelete(a, b) { return 0 }
    function moveDelete(i, a) {} function selectDelete(i) {} function addMute(t, a, b) { return 0 } function setMute(t, i, a, b) {}
    function moveMute(t, i, a) {} function selectMute(t, i) {} function removeMute(t, i) {} function activateTrack(t) {}
    function beginMuteDrag(t, i, p, item, x) {} function noteMuteGrabLoss() {} function include(i) {} function solo(i, play) {}
    function scrub(t, track, settle) {} function collapse(v) {} function bind(id, seq) { return "" } function resetBindings() {}
    function exportSummary(o) { return {summary: "Video: encode H.264 · Audio: mix to AAC", error: "", duration: 110, ranges: "2.000–30.000 s", videoKbps: 0} }
    function suggestedOutput(c, t, o) { return "file:///media/clips/session one_edited.mp4" }
    function namedOutput(n, c, t, o) { return {url: "file:///media/clips/" + n, name: n, error: ""} }
    function startExport(u, o) {} function dismissExport() {} function setGain(t, v) {} function clearRecent() {}
}
