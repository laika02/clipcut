import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Editing/export preferences, key bindings, diagnostics and appearance.
ThemedDialog {
    id: settings
    required property var app
    property string appearanceError: ""
    signal profileLogRequested
    signal themeImportRequested
    signal themeExportRequested
    objectName: "settingsDialog"
    title: "Settings"
    modal: true
    anchors.centerIn: parent
    width: Math.min(600, parent.width - 40)
    height: Math.min(parent.height - 40, topPadding + bottomPadding + (header ? header.height : 0) + tabs.implicitHeight + settingsFooter.implicitHeight + 24 + (tabs.currentIndex === 1 ? 390 : tabs.currentIndex === 2 ? diagnosticsPage.implicitHeight : tabs.currentIndex === 3 ? appearancePage.implicitHeight : editingPage.implicitHeight))

    component SettingsTab: TabButton {
        id: tab
        implicitHeight: 28
        padding: 4
        contentItem: Text {
            text: tab.text
            font: tab.font
            color: tab.checked ? appTheme.colors.text : appTheme.colors.muted
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            color: tab.hovered ? appTheme.colors.controlHover : appTheme.colors.panel
            radius: 4
            border.color: tab.activeFocus ? appTheme.colors.focus : "transparent"
            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 2
                color: tab.checked ? appTheme.colors.accent : "transparent"
            }
        }
    }
    component Note: Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        color: appTheme.colors.muted
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 12
        TabBar {
            id: tabs
            objectName: "settingsTabs"
            Layout.fillWidth: true
            implicitHeight: 28
            SettingsTab {
                text: "Editing / export"
            }
            SettingsTab {
                text: "Keyboard"
            }
            SettingsTab {
                text: "Diagnostics"
            }
            SettingsTab {
                text: "Appearance"
            }
        }
        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 0
            currentIndex: tabs.currentIndex
            ColumnLayout {
                id: editingPage
                Layout.fillHeight: false
                spacing: 8
                Label {
                    text: "Cut policy"
                }
                CompactComboBox {
                    model: ["Frame accurate", "Fast copy (snap to keyframes)"]
                    currentIndex: editor.fastCopy ? 1 : 0
                    onActivated: editor.fastCopy = currentIndex === 1
                    Layout.fillWidth: true
                }
                Note {
                    text: "Frame accurate encodes when exact cuts require it. Fast copy shows snapped ranges before export."
                }
                Label {
                    text: "Ordinary export profile"
                }
                CompactComboBox {
                    model: editor.profiles
                    textRole: "label"
                    valueRole: "id"
                    Layout.fillWidth: true
                    Component.onCompleted: currentIndex = Math.max(0, indexOfValue(editor.profile))
                    onActivated: editor.profile = currentValue
                }
                Note {
                    text: "GPU profiles appear after a real encoder probe succeeds. Selecting a profile keeps copying eligible streams."
                }
                CompactCheckBox {
                    text: "Always re-encode video"
                    checked: editor.forceEncode
                    onClicked: editor.forceEncode = checked
                }
            }
            ColumnLayout {
                id: keyboardPage
                spacing: 8
                Label {
                    text: "Edit a combination, then Enter. Empty disables it."
                    color: appTheme.colors.muted
                }
                ScrollView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    contentWidth: availableWidth
                    clip: true
                    Column {
                        width: parent.width
                        spacing: 3
                        Repeater {
                            model: editor.commands
                            RowLayout {
                                required property var modelData
                                width: parent.width
                                Label {
                                    text: modelData.label
                                    Layout.fillWidth: true
                                }
                                CompactTextField {
                                    text: modelData.key
                                    Layout.preferredWidth: 150
                                    onAccepted: {
                                        const error = editor.bind(modelData.id, text);
                                        if (error)
                                            settings.app.message = error;
                                    }
                                }
                            }
                        }
                    }
                }
                SmallButton {
                    text: "Reset bindings"
                    onClicked: editor.resetBindings()
                }
            }
            ColumnLayout {
                id: diagnosticsPage
                Layout.fillHeight: false
                spacing: 8
                Note {
                    text: preview.diagnostics || "No active preview"
                }
                Label {
                    visible: !!preview.error
                    Layout.fillWidth: true
                    text: preview.error
                    wrapMode: Text.Wrap
                    color: appTheme.colors.focus
                }
                Note {
                    text: "Profiler: " + (profiler.path || "off")
                }
                SmallButton {
                    text: profiler.path ? "Stop profiling" : "Start performance log…"
                    onClicked: profiler.path ? profiler.setPath("") : settings.profileLogRequested()
                }
                Note {
                    text: "Logs: seeks, delivered video buffers, sink statistics, UI frame intervals, memory, encoder probes, export stages."
                }
            }
            ScrollView {
                id: appearanceScroll
                Layout.minimumHeight: 0
                contentWidth: availableWidth
                contentHeight: appearancePage.implicitHeight
                clip: true
                ColumnLayout {
                    id: appearancePage
                    width: appearanceScroll.availableWidth
                    spacing: 8
                    Label {
                        text: "Theme"
                    }
                    CompactComboBox {
                        id: themeChoice
                        objectName: "themeChoice"
                        Layout.fillWidth: true
                        model: appTheme.presets
                        textRole: "label"
                        valueRole: "id"
                        currentIndex: Math.max(0, indexOfValue(appTheme.preset))
                        onActivated: {
                            appTheme.preset = currentValue;
                            settings.appearanceError = "";
                        }
                        Connections {
                            target: appTheme
                            function onChanged() {
                                themeChoice.currentIndex = Math.max(0, themeChoice.indexOfValue(appTheme.preset));
                            }
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Label {
                            text: "Background opacity"
                            Layout.preferredWidth: 140
                        }
                        Slider {
                            objectName: "backgroundOpacity"
                            Layout.fillWidth: true
                            from: 0
                            to: 1
                            stepSize: .01
                            value: appTheme.backgroundOpacity
                            onMoved: appTheme.backgroundOpacity = value
                        }
                        Label {
                            text: Math.round(appTheme.backgroundOpacity * 100) + "%"
                            Layout.preferredWidth: 35
                            horizontalAlignment: Text.AlignRight
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Label {
                            text: "Dialog / menu opacity"
                            Layout.preferredWidth: 150
                        }
                        Slider {
                            objectName: "popupOpacity"
                            Layout.fillWidth: true
                            from: 0
                            to: 1
                            stepSize: .01
                            value: appTheme.popupOpacity
                            onMoved: appTheme.popupOpacity = value
                        }
                        Label {
                            text: Math.round(appTheme.popupOpacity * 100) + "%"
                            Layout.preferredWidth: 35
                            horizontalAlignment: Text.AlignRight
                        }
                    }
                    Note {
                        text: "Text, icons, waveforms and video stay opaque. Blur comes from your compositor."
                    }
                    RowLayout {
                        SmallButton {
                            text: "Import…"
                            onClicked: settings.themeImportRequested()
                        }
                        SmallButton {
                            text: "Save as…"
                            onClicked: settings.themeExportRequested()
                        }
                        SmallButton {
                            text: "Reload"
                            onClicked: settings.appearanceError = appTheme.reload()
                        }
                        SmallButton {
                            text: "Reset opacity"
                            onClicked: appTheme.resetOpacity()
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        text: appTheme.directory
                        font.pixelSize: 10
                        color: appTheme.colors.muted
                        elide: Text.ElideMiddle
                    }
                    Label {
                        visible: !!settings.appearanceError
                        Layout.fillWidth: true
                        text: settings.appearanceError
                        color: appTheme.colors.focus
                        wrapMode: Text.Wrap
                    }
                }
            }
        }
        RowLayout {
            id: settingsFooter
            Layout.fillWidth: true
            Item {
                Layout.fillWidth: true
            }
            SmallButton {
                objectName: "settingsClose"
                text: "Close"
                onClicked: settings.close()
            }
        }
    }
}
