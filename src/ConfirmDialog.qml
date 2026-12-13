import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Dialog {
    id: dlg
    objectName: "confirmDialog"
    anchors.centerIn: Overlay.overlay
    modal: true
    focus: true
    padding: 24
    title: qsTr("Unsaved changes")
    Material.roundedScale: theme.radius

    property bool rightToLeft: false

    signal saveChosen()
    signal discardChosen()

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
        implicitWidth: 380
        implicitHeight: col.implicitHeight
        LayoutMirroring.enabled: dlg.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            id: col
            width: parent.width
            spacing: 16

            Label {
                Layout.fillWidth: true
                text: qsTr("Save your PDF arrangement before continuing? Dismissing this dialog keeps your work open.")
                wrapMode: Text.Wrap
                font.pixelSize: 13
                color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.78)
                horizontalAlignment: Text.AlignLeft
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                ToolbarButton {
                    text: qsTr("Discard")
                    onClicked: {
                        dlg.reject()
                        dlg.discardChosen()
                    }
                }

                Item { Layout.fillWidth: true }

                ToolbarButton {
                    text: qsTr("Cancel")
                    onClicked: dlg.reject()
                }

                ToolbarButton {
                    text: qsTr("Save")
                    highlighted: true
                    onClicked: {
                        dlg.accept()
                        dlg.saveChosen()
                    }
                }
            }
        }
    }
}
