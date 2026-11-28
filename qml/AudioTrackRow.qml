import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// One audio track: include, name and volume, solo, waveform/mutes, extract.
RowLayout {
    id: row
    required property int index
    required property var app
    required property var pane
    readonly property var track: editor.state.tracks[index] || ({})
    // Tracks recorded noticeably out of step with the video (exports keep them in sync).
    readonly property bool offset: Math.abs(track.offset || 0) > .1
    height: 36
    spacing: 6

    CompactCheckBox {
        checked: !!row.track.included
        implicitWidth: 22
        onClicked: editor.include(row.track.index)
        onActiveFocusChanged: if (activeFocus)
            row.pane.revealAudio(row)
        ToolTip.text: "Include · Ctrl+" + (row.track.index + 1)
        ToolTip.visible: hovered
    }
    ColumnLayout {
        Layout.preferredWidth: 94
        Layout.maximumWidth: 94
        spacing: 0
        RowLayout {
            Layout.fillWidth: true
            spacing: 3
            Label {
                Layout.fillWidth: true
                text: row.track.title || ""
                elide: Text.ElideRight
                color: row.track.included ? appTheme.colors.text : appTheme.colors.muted
            }
            Label {
                visible: row.offset
                text: "⚠"
                color: appTheme.colors.focus
                font.pixelSize: 10
                ToolTip.visible: offsetHover.hovered
                ToolTip.text: "This track starts " + Math.abs(row.track.offset).toFixed(2) + " s " + (row.track.offset > 0 ? "after" : "before") + " the video in the recording. Exports keep it aligned to the picture."
                HoverHandler {
                    id: offsetHover
                }
            }
        }
        Slider {
            id: volume
            objectName: "trackVolume"
            Layout.fillWidth: true
            Layout.preferredHeight: 14
            from: 0
            to: 2
            stepSize: .01
            padding: 0
            onMoved: editor.setGain(row.track.index, value)
            onPressedChanged: pressed ? editor.beginGesture() : editor.endGesture()
            onActiveFocusChanged: if (activeFocus)
                row.pane.revealAudio(row)
            Binding on value {
                value: row.track.gain === undefined ? 1 : row.track.gain
                when: !volume.pressed
            }
            ToolTip.visible: hovered || pressed
            ToolTip.text: "Volume " + Math.round(value * 100) + "% · double-click to reset"
            background: Rectangle {
                x: volume.leftPadding
                y: volume.topPadding + volume.availableHeight / 2 - height / 2
                width: volume.availableWidth
                height: 3
                radius: 1.5
                color: appTheme.colors.border
                Rectangle {
                    width: volume.visualPosition * parent.width
                    height: parent.height
                    radius: 1.5
                    color: row.track.gain !== undefined && row.track.gain !== 1 ? appTheme.colors.accent : appTheme.colors.muted
                }
                // 100% mark
                Rectangle {
                    x: parent.width / 2
                    width: 1
                    height: 7
                    y: -2
                    color: appTheme.colors.muted
                }
            }
            handle: Rectangle {
                x: volume.leftPadding + volume.visualPosition * (volume.availableWidth - width)
                y: volume.topPadding + volume.availableHeight / 2 - height / 2
                width: 10
                height: 10
                radius: 5
                color: volume.pressed ? appTheme.colors.accentPressed : appTheme.colors.accent
                border.color: volume.activeFocus ? appTheme.colors.focusStrong : "transparent"
            }
            TapHandler {
                acceptedButtons: Qt.LeftButton
                onDoubleTapped: editor.setGain(row.track.index, 1)
            }
        }
    }
    SmallButton {
        text: row.track.solo ? "Mix" : "Solo"
        Layout.preferredWidth: 46
        onClicked: editor.solo(row.track.index, true)
        onActiveFocusChanged: if (activeFocus)
            row.pane.revealAudio(row)
    }
    Timeline {
        Layout.fillWidth: true
        Layout.preferredHeight: 30
        viewStart: row.app.viewStart
        viewEnd: row.app.viewEnd
        editable: false
        track: row.track.index
        wave: row.track.wave || []
        onEditFocused: row.pane.revealAudio(row)
    }
    SmallButton {
        text: "Extract"
        Layout.preferredWidth: row.app.audioActionWidth
        onActiveFocusChanged: if (activeFocus)
            row.pane.revealAudio(row)
        onClicked: {
            if (row.track.modified)
                extractPopup.open();
            else
                row.app.beginExtract(row.track.index, true);
        }
        Popup {
            id: extractPopup
            y: parent.height + 4
            x: Math.min(0, parent.width - width)
            padding: 5
            onOpened: row.app.extractionPopupOpen = true
            onClosed: row.app.extractionPopupOpen = false
            Column {
                spacing: 3
                SmallButton {
                    text: "Original track"
                    onClicked: {
                        extractPopup.close();
                        row.app.beginExtract(row.track.index, true);
                    }
                }
                SmallButton {
                    text: "Edited track"
                    onClicked: {
                        extractPopup.close();
                        row.app.beginExtract(row.track.index, false);
                    }
                }
            }
        }
    }
    Shortcut {
        sequence: String(row.track.index + 1)
        enabled: row.track.index < 9 && !row.app.typing && !row.app.modal
        onActivated: editor.solo(row.track.index, true)
    }
    Shortcut {
        sequence: "Ctrl+" + (row.track.index + 1)
        enabled: row.track.index < 9 && !row.app.typing && !row.app.modal
        onActivated: editor.include(row.track.index)
    }
}
