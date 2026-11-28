import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Transport, the trim/delete timeline and one row per audio track.
Item {
    id: editArea
    required property var app
    objectName: "editPane"
    // Width of the left column (include, title/volume, solo) shared by every row.
    readonly property real labelWidth: 180

    function revealAudio(row) {
        editor.activateTrack(row.index);
        const flick = audioScroll.contentItem;
        if (flick && flick.contentY !== undefined) {
            const position = row.mapToItem(flick.contentItem, 0, 0);
            if (position.y < flick.contentY)
                flick.contentY = position.y;
            else if (position.y + row.height > flick.contentY + flick.height)
                flick.contentY = position.y + row.height - flick.height;
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 6
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            SmallButton {
                text: preview.playing ? "Ⅱ" : "▶"
                enabled: editor.state.loaded
                onClicked: editor.dispatch("play")
            }
            Label {
                text: editArea.app.clock(preview.position)
                font.family: "monospace"
            }
            Label {
                text: "/ " + editArea.app.clock(editor.state.duration)
                color: appTheme.colors.muted
            }
            Item {
                Layout.fillWidth: true
            }
            Label {
                text: "Kept " + editArea.app.clock(editor.state.keptDuration)
                color: appTheme.colors.muted
            }
            SmallButton {
                text: "−"
                onClicked: editArea.app.zoom(2)
                enabled: editor.state.loaded
                ToolTip.text: "Zoom timeline out · −"
                ToolTip.visible: hovered
            }
            SmallButton {
                text: "+"
                onClicked: editArea.app.zoom(.5)
                enabled: editor.state.loaded
                ToolTip.text: "Zoom timeline in · +"
                ToolTip.visible: hovered
            }
            SmallButton {
                text: "Fit"
                onClicked: editArea.app.fit()
                ToolTip.text: "Fit whole recording on timeline · F"
                ToolTip.visible: hovered
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 0
            Label {
                text: "TRIM / DELETES"
                font.pixelSize: 10
                color: appTheme.colors.muted
                Layout.preferredWidth: editArea.labelWidth
            }
            Timeline {
                Layout.fillWidth: true
                Layout.preferredHeight: 32
                viewStart: editArea.app.viewStart
                viewEnd: editArea.app.viewEnd
                enabled: editor.state.loaded
            }
            Item {
                Layout.preferredWidth: editArea.app.audioActionWidth + 6
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 0
            Item {
                Layout.preferredWidth: editArea.labelWidth
            }
            TimelineRuler {
                Layout.fillWidth: true
                Layout.preferredHeight: 20
                viewStart: editArea.app.viewStart
                viewEnd: editArea.app.viewEnd
            }
            Item {
                Layout.preferredWidth: editArea.app.audioActionWidth + 6
            }
        }
        ScrollView {
            id: audioScroll
            objectName: "audioScroll"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 36
            clip: true
            contentWidth: availableWidth
            ScrollBar.vertical: ScrollBar {
                objectName: "audioScrollBar"
                parent: audioScroll
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                anchors.right: parent.right
                anchors.rightMargin: editArea.app.audioActionWidth
                policy: ScrollBar.AsNeeded
                active: true
                visible: size < 1  // a full-length handle means nothing to scroll
                width: 6
                contentItem: Rectangle {
                    implicitWidth: 4
                    implicitHeight: 24
                    radius: 2
                    color: appTheme.colors.accent
                    opacity: .85
                }
            }
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            Column {
                width: audioScroll.availableWidth
                spacing: 4
                Repeater {
                    model: (editor.state.tracks || []).length
                    AudioTrackRow {
                        width: parent.width
                        app: editArea.app
                        pane: editArea
                    }
                }
                Label {
                    visible: editor.state.loaded && (editor.state.tracks || []).length === 0
                    text: "No audio tracks"
                    color: appTheme.colors.muted
                    height: 35
                }
            }
        }
    }
}
