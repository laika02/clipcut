import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Searchable list of every command; Enter runs the first match.
ThemedDialog {
    id: commands
    objectName: "commandPalette"
    title: "Commands"
    modal: true
    anchors.centerIn: parent
    width: 430
    height: Math.min(490, parent.height - 60)
    onOpened: search.forceActiveFocus()

    function run(id) {
        commands.close();
        editor.dispatch(id);
    }
    function matches(command) {
        return command.label.toLowerCase().includes(search.text.toLowerCase());
    }

    ColumnLayout {
        anchors.fill: parent
        CompactTextField {
            id: search
            Layout.fillWidth: true
            placeholderText: "Find a command…"
            onAccepted: {
                for (const command of editor.commands) {
                    if (commands.matches(command)) {
                        commands.run(command.id);
                        break;
                    }
                }
            }
        }
        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            clip: true
            Column {
                width: parent.width
                Repeater {
                    model: editor.commands
                    SmallButton {
                        required property var modelData
                        width: parent.width
                        visible: commands.matches(modelData)
                        text: modelData.label + "    " + modelData.key
                        onClicked: commands.run(modelData.id)
                    }
                }
            }
        }
    }
}
