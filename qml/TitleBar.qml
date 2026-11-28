import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Brand, clip name (drag to move, double-click to maximize), file and export
// actions, and the window controls Windows' frameless window needs.
RowLayout {
    id: bar
    required property var app
    readonly property bool windows: Qt.platform.os === "windows"
    spacing: 8

    Label {
        objectName: "brandLabel"
        text: "clipcut"
        font.pixelSize: 18
        font.weight: Font.DemiBold
    }
    Label {
        text: appVersion
        font.pixelSize: 10
        color: appTheme.colors.accent
    }
    Label {
        Layout.fillWidth: true
        text: editor.state.loading ? "Opening…" : editor.state.name || "Video surgery"
        color: appTheme.colors.muted
        elide: Text.ElideMiddle
        MouseArea {
            anchors.fill: parent
            onPressed: bar.app.startSystemMove()
            onDoubleClicked: bar.app.toggleMaximized()
        }
    }
    SmallButton {
        text: "Open"
        onClicked: bar.app.requestOpen()
        ToolTip.text: "Open · Ctrl+O"
        ToolTip.visible: hovered
    }
    SmallButton {
        id: recentButton
        objectName: "recentButton"
        text: "▾"
        enabled: editor.recent.length > 0
        onClicked: recentMenu.open()
        ToolTip.text: "Recent recordings"
        ToolTip.visible: hovered
        RecentMenu {
            id: recentMenu
            y: recentButton.height + 4
            x: recentButton.width - width
            app: bar.app
        }
    }
    SmallButton {
        primary: true
        text: "Export"
        enabled: editor.state.loaded && !editor.job.running
        onClicked: bar.app.openExport()
    }
    SmallButton {
        text: "⋯"
        onClicked: bar.app.openSettings()
        ToolTip.text: "Settings · Ctrl+,"
        ToolTip.visible: hovered
    }
    SmallButton {
        visible: bar.windows
        text: "−"
        onClicked: bar.app.showMinimized()
        ToolTip.text: "Minimize"
        ToolTip.visible: hovered
    }
    SmallButton {
        visible: bar.windows
        text: bar.app.visibility === Window.Maximized ? "▣" : "□"
        onClicked: bar.app.toggleMaximized()
        ToolTip.text: "Maximize / restore"
        ToolTip.visible: hovered
    }
    SmallButton {
        visible: bar.windows
        text: "×"
        onClicked: bar.app.close()
        ToolTip.text: "Close"
        ToolTip.visible: hovered
    }
}
