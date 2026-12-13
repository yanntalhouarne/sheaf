import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Popup {
    id: help
    objectName: "help"
    anchors.centerIn: Overlay.overlay
    modal: true
    focus: true
    padding: 24

    property bool rightToLeft: false

    background: Rectangle {
        color: theme.background
        border.color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.20)
        border.width: 1
        radius: theme.radius
    }

    Overlay.modal: Rectangle {
        color: Qt.rgba(0, 0, 0, theme.light ? 0.28 : 0.62)
    }

    ColumnLayout {
        spacing: 10
        LayoutMirroring.enabled: help.rightToLeft
        LayoutMirroring.childrenInherit: true

        Label {
            text: qsTr("Keyboard Shortcuts")
            font.pixelSize: 16
            font.weight: Font.DemiBold
            horizontalAlignment: Text.AlignLeft
        }

        Repeater {
            model: [
                { keys: "Tab", action: qsTr("Switch between Pages and Read modes") },
                { keys: "O / A", action: qsTr("Open or add PDFs and images") },
                { keys: "Ctrl+F", action: qsTr("Find text in document") },
                { keys: "S", action: qsTr("Toggle Sign & Fill mode") },
                { keys: "T / G / F", action: qsTr("Outline / Go to page / Fit width or page") },
                { keys: "Ctrl+C / Ctrl+Shift+C", action: qsTr("Copy selected text / Copy full page text") },
                { keys: "Arrows / HJKL", action: qsTr("Scroll or move focus across pages") },
                { keys: "Space / PgUp / PgDn", action: qsTr("Read page / Scroll by screen") },
                { keys: "X / Ctrl+A", action: qsTr("Toggle page selection / select all") },
                { keys: "R / Shift+R", action: qsTr("Rotate clockwise / counterclockwise") },
                { keys: "[ / ]", action: qsTr("Move selected pages earlier / later") },
                { keys: "D / Delete", action: qsTr("Duplicate / Remove selected pages") },
                { keys: "E / Shift+S / C", action: qsTr("Extract / Split / Compress PDF") },
                { keys: "Ctrl+S", action: qsTr("Save PDF") },
                { keys: "Ctrl+Z / Ctrl+Shift+Z", action: qsTr("Undo / Redo") },
                { keys: "+ / - / 0 / Pinch", action: qsTr("Zoom in / out / reset") },
                { keys: "? / Q", action: qsTr("Show shortcuts / Quit") }
            ]

            delegate: RowLayout {
                required property var modelData
                spacing: 24

                Label {
                    Layout.preferredWidth: 168
                    text: modelData.keys
                    color: theme.accent
                    font.pixelSize: 13
                    font.bold: true
                    horizontalAlignment: Text.AlignLeft
                }
                Label {
                    Layout.fillWidth: true
                    text: modelData.action
                    font.pixelSize: 13
                    horizontalAlignment: Text.AlignLeft
                }
            }
        }
    }
}
