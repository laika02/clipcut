import QtQuick
import QtQuick.Controls

// The video, its crop overlay and, before a clip is open, the empty state.
Item {
    id: pane
    required property var app
    objectName: "previewPane"

    Rectangle {
        anchors.fill: parent
        color: appTheme.backgrounds.videoBackground
        radius: 5
    }
    Item {
        id: picture
        property real aspect: editor.state.width > 0 ? editor.state.width * editor.state.sar / editor.state.height : 16 / 9
        // Keep the complete crop handle inside the preview pane,
        // including its clickable half outside a full-frame crop.
        width: Math.max(0, Math.min(pane.width - 16, (pane.height - 16) * aspect))
        height: width / aspect
        anchors.centerIn: parent
        Component.onCompleted: {
            const video = Qt.createQmlObject(videoComponent, picture, "VideoSurface");
            video.anchors.fill = picture;
            Qt.callLater(() => preview.attach(video));
        }
        CropOverlay {
            objectName: "cropOverlay"
            z: 2
            anchors.fill: parent
            inputSurface: pane
            inputOrigin: Qt.point(picture.x, picture.y)
            visible: editor.state.loaded
        }
    }
    Column {
        anchors.centerIn: parent
        spacing: 8
        visible: !editor.state.loaded
        Label {
            anchors.horizontalCenter: parent.horizontalCenter
            text: editor.state.loading ? "Opening recording…" : "Open a recording, or drop one here, to begin"
            color: appTheme.colors.muted
        }
        Label {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: !editor.state.loading && editor.recent.length > 0
            text: "Recent"
            font.pixelSize: 10
            color: appTheme.colors.muted
            topPadding: 6
        }
        Repeater {
            model: editor.state.loading ? [] : editor.recent.slice(0, 5)
            SmallButton {
                required property string modelData
                anchors.horizontalCenter: parent.horizontalCenter
                text: files.fileName(modelData)
                onClicked: pane.app.openUrl(files.fromPath(modelData))
                ToolTip.text: files.folderName(modelData)
                ToolTip.visible: hovered
                ToolTip.delay: 600
            }
        }
    }
    Label {
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.margins: 8
        visible: editor.state.loaded
        text: editor.state.cropW + " × " + editor.state.cropH
        color: appTheme.colors.muted
        font.pixelSize: 10
    }
}
