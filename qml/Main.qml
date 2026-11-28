import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQml

// The editor window: layout, window-level state and actions, shortcuts and dialogs.
// Components receive this window as `app` and call the functions below.
ApplicationWindow {
    id: root
    width: 1180
    height: 780
    minimumWidth: 800
    minimumHeight: 420
    visible: true
    title: "ClipCut" + (editor.state.name ? " · " + editor.state.name : "")
    color: "transparent"
    flags: Qt.platform.os === "windows" ? Qt.Window | Qt.FramelessWindowHint : Qt.Window
    background: Rectangle {
        color: appTheme.backgrounds.window
        radius: Qt.platform.os === "windows" ? 4 : 0
    }
    font.family: appTheme.fontFamily
    font.pixelSize: 12
    palette.window: appTheme.colors.window
    palette.base: appTheme.colors.panel
    palette.text: appTheme.colors.text
    palette.button: appTheme.colors.control
    palette.buttonText: appTheme.colors.text
    palette.highlight: appTheme.colors.accent
    palette.mid: appTheme.colors.border
    palette.dark: appTheme.colors.border
    palette.light: appTheme.colors.border
    palette.windowText: appTheme.colors.text
    palette.highlightedText: appTheme.colors.accentText

    // Visible part of the timeline, in seconds.
    property real viewStart: 0
    property real viewEnd: Math.max(1, editor.state.duration)
    property bool allowClose: false
    property string pendingAction: ""
    property url pendingUrl: ""
    property bool extractionPopupOpen: false
    property string message: ""
    property string loadedPath: ""
    property var outputOptions: ({})
    property url proposedOutput: ""
    readonly property real audioActionWidth: Math.max(28, extractMetrics.width + 20)
    readonly property bool typing: activeFocusItem && (activeFocusItem instanceof TextInput || activeFocusItem instanceof TextEdit)
    readonly property bool modal: settings.opened || exportSheet.opened || warning.opened || paletteSheet.opened || extractionPopupOpen || openFile.visible || outputName.opened || replaceOutput.opened || profileFile.visible || exportDetails.opened

    TextMetrics {
        id: extractMetrics
        font: root.font
        text: "Extract"
    }

    function clock(t) {
        if (!isFinite(t))
            return "00:00.000";
        const s = Math.max(0, t);
        return (s >= 3600 ? Math.floor(s / 3600) + ":" : "") + String(Math.floor(s / 60) % 60).padStart(2, "0") + ":" + String(Math.floor(s) % 60).padStart(2, "0") + "." + String(Math.floor(s * 1000) % 1000).padStart(3, "0");
    }
    function zoom(factor) {
        const span = Math.max(1, Math.min(editor.state.duration, (viewEnd - viewStart) * factor));
        viewStart = Math.max(0, Math.min(editor.state.duration - span, preview.position - span / 2));
        viewEnd = viewStart + span;
    }
    function fit() {
        viewStart = 0;
        viewEnd = Math.max(1, editor.state.duration);
    }
    function resizePreview(delta) {
        editPane.SplitView.preferredHeight = Math.max(134, Math.min(workspace.height - viewport.SplitView.minimumHeight - 10, editPane.height - delta));
    }
    function toggleMaximized() {
        visibility === Window.Maximized ? showNormal() : showMaximized();
    }
    function openExport() {
        exportSheet.open();
    }
    function openSettings() {
        settings.open();
    }
    function requestOpen() {
        if (editor.state.dirty) {
            pendingAction = "open";
            warning.open();
        } else
            openFile.open();
    }
    // Opens a recording from the recent list or a drop, confirming unsaved edits first.
    function openUrl(url) {
        if (editor.state.dirty) {
            pendingAction = "url";
            pendingUrl = url;
            warning.open();
            return;
        }
        editor.open(url);
        viewStart = 0;
        viewEnd = 1;
    }
    function beginOutput(options) {
        outputOptions = options;
        outputName.open();
    }
    function beginExtract(index, original) {
        beginOutput({
            extractTrack: index,
            original: original
        });
    }
    function saveNamedOutput() {
        const result = editor.namedOutput(exportName.text, outputOptions.compress || false, outputOptions.extractTrack === undefined ? -1 : outputOptions.extractTrack, outputOptions.original || false);
        if (result.error) {
            outputName.error = result.error;
            return;
        }
        proposedOutput = result.url;
        if (files.exists(proposedOutput)) {
            replaceOutput.open();
            return;
        }
        commitOutput();
    }
    function commitOutput() {
        const options = Object.assign({}, outputOptions, {
            overwrite: true
        });
        outputName.close();
        exportSheet.close();
        editor.startExport(proposedOutput, options);
    }

    onClosing: close => {
        if ((editor.job.running || editor.state.dirty) && !allowClose) {
            close.accepted = false;
            pendingAction = "close";
            warning.open();
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 14
        spacing: 9
        TitleBar {
            Layout.fillWidth: true
            app: root
        }
        SplitView {
            id: workspace
            objectName: "workspaceSplit"
            Layout.fillWidth: true
            Layout.fillHeight: true
            orientation: Qt.Vertical
            handle: Item {
                objectName: "previewDivider"
                implicitHeight: 10
                Rectangle {
                    anchors.centerIn: parent
                    width: 36
                    height: 2
                    radius: 1
                    color: parent.SplitHandle.pressed ? appTheme.colors.focus : parent.SplitHandle.hovered ? appTheme.colors.accent : appTheme.colors.divider
                }
                ToolTip.visible: SplitHandle.hovered
                ToolTip.text: "Resize preview · drag or Alt+Shift+Up/Down"
            }
            PreviewPane {
                id: viewport
                app: root
                SplitView.fillHeight: true
                SplitView.minimumHeight: editor.job.running || editor.state.exportState ? 72 : 100
            }
            EditPane {
                id: editPane
                app: root
                SplitView.minimumHeight: 134
                SplitView.preferredHeight: Math.max(134, Math.min(300, root.height < 550 ? 146 : root.height * .38))
            }
        }
        Label {
            Layout.fillWidth: true
            text: root.message || preview.error || "Ctrl-drag: delete / track mute · I / O trim · Ctrl+K commands"
            color: root.message || preview.error ? appTheme.colors.focus : appTheme.colors.muted
            font.pixelSize: 11
            elide: Text.ElideRight
        }
        ExportStatus {
            Layout.fillWidth: true
            Layout.preferredHeight: 50
            onDetailsRequested: exportDetails.open()
        }
    }

    // Drop a recording anywhere on the window to open it.
    DropArea {
        id: drop
        anchors.fill: parent
        onEntered: drag => drag.accepted = drag.hasUrls
        onDropped: drop => {
            if (drop.hasUrls)
                root.openUrl(drop.urls[0]);
        }
        Rectangle {
            anchors.fill: parent
            anchors.margins: 6
            visible: drop.containsDrag
            color: appTheme.withAlpha(appTheme.colors.accent, .12)
            border.color: appTheme.colors.accent
            border.width: 2
            radius: 6
            Label {
                anchors.centerIn: parent
                text: "Drop to open"
                font.pixelSize: 16
            }
        }
    }

    // Native system move/resize keeps the translucent Windows surface usable.
    Repeater {
        model: Qt.platform.os !== "windows" ? [] : [
            {
                edges: Qt.LeftEdge | Qt.TopEdge,
                x: 0,
                y: 0,
                w: 8,
                h: 8,
                cursor: Qt.SizeFDiagCursor
            },
            {
                edges: Qt.RightEdge | Qt.TopEdge,
                x: root.width - 8,
                y: 0,
                w: 8,
                h: 8,
                cursor: Qt.SizeBDiagCursor
            },
            {
                edges: Qt.LeftEdge | Qt.BottomEdge,
                x: 0,
                y: root.height - 8,
                w: 8,
                h: 8,
                cursor: Qt.SizeBDiagCursor
            },
            {
                edges: Qt.RightEdge | Qt.BottomEdge,
                x: root.width - 8,
                y: root.height - 8,
                w: 8,
                h: 8,
                cursor: Qt.SizeFDiagCursor
            },
            {
                edges: Qt.LeftEdge,
                x: 0,
                y: 8,
                w: 5,
                h: root.height - 16,
                cursor: Qt.SizeHorCursor
            },
            {
                edges: Qt.RightEdge,
                x: root.width - 5,
                y: 8,
                w: 5,
                h: root.height - 16,
                cursor: Qt.SizeHorCursor
            },
            {
                edges: Qt.TopEdge,
                x: 8,
                y: 0,
                w: root.width - 16,
                h: 5,
                cursor: Qt.SizeVerCursor
            },
            {
                edges: Qt.BottomEdge,
                x: 8,
                y: root.height - 5,
                w: root.width - 16,
                h: 5,
                cursor: Qt.SizeVerCursor
            }
        ]
        MouseArea {
            required property var modelData
            z: 100
            x: modelData.x
            y: modelData.y
            width: modelData.w
            height: modelData.h
            enabled: root.visibility !== Window.Maximized
            cursorShape: modelData.cursor
            onPressed: root.startSystemResize(modelData.edges)
        }
    }

    // Edit handles own the arrow and Delete keys while focused.
    readonly property bool handleFocused: activeFocusItem !== null && ["editHandle", "deleteRegion", "muteRegion", "muteHandle"].includes(activeFocusItem.objectName)
    Instantiator {
        model: editor.commands
        delegate: Shortcut {
            required property var modelData
            sequence: modelData.key
            enabled: !root.modal && !root.typing && !(root.handleFocused && ["back", "forward", "jumpBack", "jumpForward", "removeDelete"].includes(modelData.id))
            onActivated: editor.dispatch(modelData.id)
        }
    }
    Connections {
        target: editor
        function onRequest(action) {
            if (action === "open")
                root.requestOpen();
            else if (action === "settings")
                settings.open();
            else if (action === "export")
                exportSheet.open();
            else if (action === "palette")
                paletteSheet.open();
            else if (action === "morePreview")
                root.resizePreview(24);
            else if (action === "moreAudio")
                root.resizePreview(-24);
            else if (action === "zoomIn")
                root.zoom(.5);
            else if (action === "zoomOut")
                root.zoom(2);
            else if (action === "fit")
                root.fit();
        }
        function onNotice(text) {
            root.message = text;
            messageTimer.restart();
        }
        function onChanged() {
            if (editor.state.loaded && (root.loadedPath !== editor.state.path || root.viewEnd > editor.state.duration)) {
                root.loadedPath = editor.state.path;
                root.viewStart = 0;
                root.viewEnd = editor.state.duration;
            }
        }
    }
    Timer {
        id: messageTimer
        interval: 12000
        onTriggered: root.message = ""
    }

    FileBrowser {
        id: openFile
        objectName: "openBrowser"
        title: "Open recording"
        nameFilters: ["Video (*.mkv *.mp4 *.mov *.webm *.avi *.m4v)", "All files (*)"]
        onAccepted: {
            editor.open(selectedFile);
            root.viewStart = 0;
            root.viewEnd = 1;
        }
    }
    ThemedDialog {
        id: outputName
        objectName: "outputNameDialog"
        title: "Export name"
        modal: true
        anchors.centerIn: parent
        width: Math.min(460, root.width - 40)
        property string error: ""
        property string defaultName: files.name(editor.suggestedOutput(root.outputOptions.compress || false, root.outputOptions.extractTrack === undefined ? -1 : root.outputOptions.extractTrack, root.outputOptions.original || false))
        onOpened: {
            error = "";
            exportName.clear();
            Qt.callLater(() => exportName.forceActiveFocus());
        }
        ColumnLayout {
            width: parent.width
            spacing: 8
            CompactTextField {
                id: exportName
                objectName: "exportName"
                Layout.fillWidth: true
                placeholderText: outputName.defaultName
                palette.placeholderText: appTheme.colors.muted
                selectByMouse: true
                onAccepted: root.saveNamedOutput()
            }
            Label {
                Layout.fillWidth: true
                text: "Saves beside the imported clip. Enter uses the default name."
                font.pixelSize: 11
                color: appTheme.colors.muted
                wrapMode: Text.Wrap
            }
            Label {
                Layout.fillWidth: true
                text: files.path(files.parent(editor.suggestedOutput()))
                color: appTheme.colors.muted
                font.pixelSize: 11
                elide: Text.ElideMiddle
            }
            Label {
                visible: !!outputName.error
                Layout.fillWidth: true
                text: outputName.error
                color: appTheme.colors.focus
                wrapMode: Text.Wrap
            }
            RowLayout {
                Item {
                    Layout.fillWidth: true
                }
                SmallButton {
                    text: "Cancel"
                    onClicked: outputName.close()
                }
                SmallButton {
                    primary: true
                    text: "Export"
                    onClicked: root.saveNamedOutput()
                }
            }
        }
    }
    ThemedDialog {
        id: replaceOutput
        objectName: "replaceOutputDialog"
        title: "Replace existing file?"
        modal: true
        anchors.centerIn: parent
        width: 350
        standardButtons: Dialog.Yes | Dialog.No
        Label {
            width: parent.width
            text: files.name(root.proposedOutput)
            wrapMode: Text.Wrap
            color: appTheme.colors.muted
        }
        onAccepted: root.commitOutput()
    }
    ThemedDialog {
        id: exportDetails
        objectName: "exportDetails"
        title: "Export error"
        modal: true
        anchors.centerIn: parent
        width: Math.min(700, root.width - 40)
        height: Math.min(450, root.height - 40)
        standardButtons: Dialog.Close
        ScrollView {
            anchors.fill: parent
            clip: true
            TextArea {
                readOnly: true
                wrapMode: Text.Wrap
                selectByMouse: true
                font.pixelSize: 11
                text: editor.state.exportMessage + (editor.state.exportLog ? "\n\nStages run:\n" + editor.state.exportLog : "")
            }
        }
    }
    ThemedDialog {
        id: warning
        objectName: "warningDialog"
        width: 350
        title: editor.job.running ? "Export is running" : "Discard unfinished edits?"
        modal: true
        anchors.centerIn: parent
        standardButtons: Dialog.Discard | Dialog.Cancel
        Label {
            text: editor.job.running ? "Leaving cancels the current export." : "Your edits exist only for this session."
            color: appTheme.colors.muted
        }
        onDiscarded: {
            if (root.pendingAction === "close") {
                editor.job.cancel();
                root.allowClose = true;
                root.close();
            } else if (root.pendingAction === "url") {
                warning.close();
                editor.open(root.pendingUrl);
                root.viewStart = 0;
                root.viewEnd = 1;
            } else
                openFile.open();
        }
    }
    ExportSheet {
        id: exportSheet
        app: root
    }
    SettingsDialog {
        id: settings
        app: root
        onProfileLogRequested: profileFile.open()
        onThemeImportRequested: themeImport.open()
        onThemeExportRequested: themeExport.open()
    }
    CommandPalette {
        id: paletteSheet
    }
    FileBrowser {
        id: profileFile
        objectName: "profileBrowser"
        title: "Performance log"
        saveMode: true
        nameFilters: ["JSON Lines (*.jsonl)"]
        onAccepted: profiler.setPath(selectedFile)
    }
    FileBrowser {
        id: themeImport
        title: "Import theme"
        nameFilters: ["ClipCut theme (*.json)"]
        onAccepted: settings.appearanceError = appTheme.importTheme(selectedFile)
    }
    FileBrowser {
        id: themeExport
        title: "Export theme"
        saveMode: true
        selectedFile: files.resolve("clipcut-theme.json", files.initialFolder)
        nameFilters: ["ClipCut theme (*.json)"]
        onAccepted: settings.appearanceError = appTheme.exportTheme(selectedFile)
    }
}
