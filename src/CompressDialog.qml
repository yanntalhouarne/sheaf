import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Dialog {
    id: dlg
    objectName: "compressDialog"
    anchors.centerIn: Overlay.overlay
    modal: true
    focus: true
    padding: 24
    title: qsTr("Compress PDF")
    Material.roundedScale: theme.radius

    property bool rightToLeft: false
    property string selectedPreset: "ebook"

    signal compressConfirmed(string preset)

    background: Rectangle {
        color: theme.background
        border.color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.20)
        border.width: 1
        radius: theme.radius
    }

    Overlay.modal: Rectangle {
        color: Qt.rgba(0, 0, 0, theme.light ? 0.28 : 0.62)
    }

    contentItem: Item {
        implicitWidth: 420
        implicitHeight: col.implicitHeight
        LayoutMirroring.enabled: dlg.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            id: col
            width: parent.width
            spacing: 14

            Label {
                Layout.fillWidth: true
                text: qsTr("Choose a quality preset for the compressed copy. Your original files are never modified.")
                wrapMode: Text.Wrap
                color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.72)
                font.pixelSize: 13
                horizontalAlignment: Text.AlignLeft
            }

            Label {
                Layout.fillWidth: true
                visible: !backend.ghostscriptAvailable
                text: qsTr("Ghostscript (gs) is not installed, so compression is unavailable.")
                wrapMode: Text.Wrap
                color: theme.colors.red
                font.pixelSize: 13
                horizontalAlignment: Text.AlignLeft
            }

            Repeater {
                model: [
                    {
                        id: "screen",
                        title: qsTr("Smallest (72 dpi)"),
                        desc: qsTr("Best for email attachments and chat uploads.")
                    },
                    {
                        id: "ebook",
                        title: qsTr("Balanced (150 dpi)"),
                        desc: qsTr("Sharp text and clean images at a fraction of the size.")
                    },
                    {
                        id: "printer",
                        title: qsTr("Print quality (300 dpi)"),
                        desc: qsTr("High resolution with lossless structure cleanup.")
                    }
                ]

                delegate: Rectangle {
                    required property var modelData
                    Layout.fillWidth: true
                    implicitHeight: optionCol.implicitHeight + 20
                    radius: Math.min(6, theme.radius)
                    color: dlg.selectedPreset === modelData.id
                        ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.14)
                        : Qt.tint(theme.background, Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.05))
                    border.width: dlg.selectedPreset === modelData.id ? 2 : 1
                    border.color: dlg.selectedPreset === modelData.id
                        ? theme.accent
                        : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.14)

                    ColumnLayout {
                        id: optionCol
                        anchors.fill: parent
                        anchors.margins: 10
                        spacing: 2

                        Label {
                            Layout.fillWidth: true
                            text: modelData.title
                            font.pixelSize: 14
                            font.weight: Font.DemiBold
                            color: dlg.selectedPreset === modelData.id ? theme.accent : theme.foreground
                            horizontalAlignment: Text.AlignLeft
                        }
                        Label {
                            Layout.fillWidth: true
                            text: modelData.desc
                            font.pixelSize: 12
                            wrapMode: Text.Wrap
                            color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.68)
                            horizontalAlignment: Text.AlignLeft
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: dlg.selectedPreset = modelData.id
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 6
                spacing: 10

                Item { Layout.fillWidth: true }

                ToolbarButton {
                    text: qsTr("Cancel")
                    onClicked: dlg.reject()
                }
                ToolbarButton {
                    objectName: "compressAcceptButton"
                    text: qsTr("Choose Output…")
                    highlighted: true
                    enabled: backend.ghostscriptAvailable && !backend.empty
                    onClicked: {
                        dlg.accept()
                        dlg.compressConfirmed(dlg.selectedPreset)
                    }
                }
            }
        }
    }
}
