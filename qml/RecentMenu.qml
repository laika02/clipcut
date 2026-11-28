import QtQuick
import QtQuick.Controls

// Recently opened recordings (files that no longer exist are left out).
Menu {
    id: menu
    required property var app
    background: Rectangle {
        implicitWidth: 320
        color: appTheme.popupBackgrounds.panel
        radius: 4
        border.color: appTheme.colors.border
    }
    Repeater {
        model: editor.recent
        MenuItem {
            required property string modelData
            text: files.fileName(modelData)
            ToolTip.text: files.folderName(modelData)
            ToolTip.visible: hovered
            ToolTip.delay: 600
            onTriggered: menu.app.openUrl(files.fromPath(modelData))
        }
    }
    MenuSeparator {}
    MenuItem {
        text: "Clear list"
        onTriggered: editor.clearRecent()
    }
}
