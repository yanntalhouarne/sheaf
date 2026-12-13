import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Dialog {
    id: dlg
    objectName: "goToPageDialog"
    anchors.centerIn: Overlay.overlay
    modal: true
    focus: true
    padding: 24
    title: qsTr("Go to page")
    Material.roundedScale: theme.radius

    property bool rightToLeft: false

    onOpened: {
        pageField.text = String(Math.max(1, backend.currentIndex + 1))
        pageField.forceActiveFocus()
        pageField.selectAll()
    }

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
        implicitWidth: 300
        implicitHeight: col.implicitHeight
        LayoutMirroring.enabled: dlg.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            id: col
            width: parent.width
            spacing: 14

            TextField {
                id: pageField
                objectName: "goToPageField"
                Layout.fillWidth: true
                placeholderText: {
                    void translator.language
                    return qsTr("Page number (1–%1)").arg(Number(Math.max(1, backend.pageCount)).toLocaleString(Qt.locale(), 'f', 0))
                }
                validator: IntValidator {
                    bottom: 1
                    top: Math.max(1, backend.pageCount)
                }
                Material.roundedScale: theme.radius
                onAccepted: dlg.jump()
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Item { Layout.fillWidth: true }

                ToolbarButton {
                    text: qsTr("Cancel")
                    onClicked: dlg.reject()
                }
                ToolbarButton {
                    text: qsTr("Jump")
                    highlighted: true
                    enabled: pageField.acceptableInput
                    onClicked: dlg.jump()
                }
            }
        }
    }

    function jump() {
        const num = parseInt(pageField.text, 10)
        if (!isNaN(num) && num >= 1 && num <= backend.pageCount) {
            backend.jumpToPage(num - 1)
            dlg.accept()
        }
    }
}
