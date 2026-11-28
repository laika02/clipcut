import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Progress of the running export, then its result.
Rectangle {
    id: status
    signal detailsRequested
    objectName: "exportStatus"
    visible: editor.job.running || !!editor.state.exportState
    radius: 4
    color: appTheme.backgrounds.status
    border.color: appTheme.colors.accent

    RowLayout {
        anchors.fill: parent
        anchors.margins: 8
        spacing: 10
        BusyIndicator {
            visible: editor.job.running
            running: editor.job.running
            implicitWidth: 22
            implicitHeight: 22
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            Label {
                Layout.fillWidth: true
                font.weight: Font.DemiBold
                color: appTheme.colors.text
                text: editor.job.running ? "Exporting · " + Math.round(editor.job.progress * 100) + "%" : editor.state.exportState === "done" ? "✓ Export complete" : editor.state.exportState === "cancelled" ? "Export cancelled" : "Export failed"
            }
            Label {
                Layout.fillWidth: true
                color: appTheme.colors.muted
                font.pixelSize: 11
                elide: Text.ElideMiddle
                text: editor.job.running ? editor.job.status : editor.state.exportState === "done" ? editor.state.exportPath : editor.state.exportMessage
            }
        }
        SmallButton {
            visible: editor.job.running
            text: "Cancel"
            onClicked: editor.job.cancel()
        }
        SmallButton {
            visible: editor.state.exportState === "done"
            text: "Open folder"
            onClicked: files.revealFolder(editor.state.exportPath)
        }
        SmallButton {
            visible: editor.state.exportState === "error"
            text: "Details"
            onClicked: status.detailsRequested()
        }
        SmallButton {
            visible: !editor.job.running
            text: "×"
            onClicked: editor.dismissExport()
        }
    }
    ProgressBar {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 3
        visible: editor.job.running
        value: editor.job.progress
    }
}
