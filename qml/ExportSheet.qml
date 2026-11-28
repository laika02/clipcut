import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Export options, the resulting plan and final duration.
ThemedDialog {
    id: sheet
    required property var app
    objectName: "exportSheet"
    title: "Export"
    modal: true
    anchors.centerIn: parent
    width: 440

    function values() {
        return {
            compress: compress.checked,
            targetMB: Number(target.text),
            scale: scale.currentValue,
            reduceFps: fps.checked,
            overwrite: true
        };
    }
    // Re-evaluated whenever the edits or export preferences change.
    property var summary: {
        const dependencies = [editor.state, editor.fastCopy, editor.profile, editor.forceEncode];
        return editor.exportSummary(values());
    }

    ColumnLayout {
        width: parent.width
        spacing: 8
        CompactCheckBox {
            text: "Collapse selected audio into one track"
            checked: editor.state.collapse
            onClicked: editor.collapse(checked)
        }
        CompactCheckBox {
            id: compress
            text: "Compress and re-encode"
        }
        GridLayout {
            visible: compress.checked
            columns: 2
            columnSpacing: 12
            Label {
                text: "Target MB"
            }
            CompactTextField {
                id: target
                objectName: "compressTarget"
                text: "20"
                Layout.preferredWidth: 100
                validator: DoubleValidator {
                    bottom: 1
                    top: 100000
                }
            }
            Label {
                text: "Dimensions"
            }
            CompactComboBox {
                id: scale
                textRole: "label"
                valueRole: "value"
                model: [
                    {
                        label: "100%",
                        value: 1
                    },
                    {
                        label: "75%",
                        value: .75
                    },
                    {
                        label: "50%",
                        value: .5
                    },
                    {
                        label: "25%",
                        value: .25
                    }
                ]
            }
            CompactCheckBox {
                id: fps
                text: "Reduce above 30 fps to 30"
                checked: true
                Layout.columnSpan: 2
            }
        }
        Label {
            Layout.fillWidth: true
            text: sheet.summary.error || sheet.summary.summary
            color: sheet.summary.error ? appTheme.colors.focus : appTheme.colors.text
            wrapMode: Text.Wrap
        }
        Label {
            Layout.fillWidth: true
            text: "Final duration " + sheet.app.clock(sheet.summary.duration) + (compress.checked ? " · Video " + sheet.summary.videoKbps + " kb/s" : "")
            color: appTheme.colors.muted
            wrapMode: Text.Wrap
        }
        Label {
            visible: editor.fastCopy
            Layout.fillWidth: true
            text: "Effective copy ranges: " + sheet.summary.ranges
            color: appTheme.colors.muted
            font.pixelSize: 11
            wrapMode: Text.Wrap
        }
        Label {
            text: "Profile: " + (compress.checked ? "CPU · Two pass" : editor.profile)
            color: appTheme.colors.muted
        }
        RowLayout {
            Item {
                Layout.fillWidth: true
            }
            SmallButton {
                text: "Cancel"
                onClicked: sheet.close()
            }
            SmallButton {
                primary: true
                text: "Export…"
                enabled: !sheet.summary.error && target.acceptableInput
                onClicked: sheet.app.beginOutput(sheet.values())
            }
        }
    }
}
