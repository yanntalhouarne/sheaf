import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Dialog {
    id: dlg
    objectName: "splitDialog"
    anchors.centerIn: Overlay.overlay
    modal: true
    focus: true
    padding: 24
    title: qsTr("Split PDF")
    Material.roundedScale: theme.radius

    property bool rightToLeft: false
    property string mode: "after_current"
    property int everyN: 2
    property string errorText: ""

    signal splitConfirmed(string mode, int everyN, string rangesSpec)

    onOpened: {
        errorText = ""
        if (backend.pageCount < 2 && mode === "after_current")
            mode = "each_page"
        if (mode === "ranges")
            rangesField.forceActiveFocus()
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
        implicitWidth: 440
        implicitHeight: col.implicitHeight
        LayoutMirroring.enabled: dlg.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            id: col
            width: parent.width
            spacing: 12

            Label {
                Layout.fillWidth: true
                text: qsTr("Split into numbered PDF files in a folder you choose.")
                wrapMode: Text.Wrap
                font.pixelSize: 13
                color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.72)
                horizontalAlignment: Text.AlignLeft
            }

            Repeater {
                model: [
                    {
                        id: "after_current",
                        title: qsTr("Split into two after page %1")
                            .arg(Number(Math.max(1, backend.currentIndex + 1)).toLocaleString(Qt.locale(), 'f', 0)),
                        desc: qsTr("Creates two PDFs split right after the focused page."),
                        enabled: backend.pageCount >= 2
                    },
                    {
                        id: "each_page",
                        title: qsTr("One PDF per page"),
                        desc: qsTr("Saves each page as its own standalone PDF."),
                        enabled: backend.pageCount >= 1
                    },
                    {
                        id: "every_n",
                        title: qsTr("Every N pages"),
                        desc: qsTr("Groups pages into equal-sized chunks."),
                        enabled: backend.pageCount >= 1
                    },
                    {
                        id: "ranges",
                        title: qsTr("Custom page ranges"),
                        desc: qsTr("For example: 1-3, 4-6, 7"),
                        enabled: backend.pageCount >= 1
                    }
                ]

                delegate: Rectangle {
                    required property var modelData
                    Layout.fillWidth: true
                    implicitHeight: rowCol.implicitHeight + 18
                    radius: Math.min(6, theme.radius)
                    opacity: modelData.enabled ? 1.0 : 0.45
                    color: dlg.mode === modelData.id
                        ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.14)
                        : Qt.tint(theme.background, Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.05))
                    border.width: dlg.mode === modelData.id ? 2 : 1
                    border.color: dlg.mode === modelData.id
                        ? theme.accent
                        : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.14)

                    ColumnLayout {
                        id: rowCol
                        anchors.fill: parent
                        anchors.margins: 9
                        spacing: 2

                        Label {
                            Layout.fillWidth: true
                            text: modelData.title
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                            color: dlg.mode === modelData.id ? theme.accent : theme.foreground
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
                        enabled: modelData.enabled
                        onClicked: {
                            dlg.mode = modelData.id
                            dlg.errorText = ""
                            if (modelData.id === "ranges")
                                rangesField.forceActiveFocus()
                        }
                    }
                }
            }

            // Extra input for "Every N pages".
            RowLayout {
                Layout.fillWidth: true
                visible: dlg.mode === "every_n"
                spacing: 12

                Label {
                    text: qsTr("Pages per file")
                    font.pixelSize: 13
                }

                SpinBox {
                    id: everySpin
                    from: 1
                    to: Math.max(1, backend.pageCount)
                    value: dlg.everyN
                    Material.roundedScale: theme.radius
                    onValueChanged: dlg.everyN = value
                }

                Item { Layout.fillWidth: true }
            }

            // Extra input for "Custom page ranges".
            TextField {
                id: rangesField
                objectName: "splitRangesField"
                Layout.fillWidth: true
                visible: dlg.mode === "ranges"
                placeholderText: qsTr("Ranges (e.g. 1-3, 4-6, 7)")
                Material.roundedScale: theme.radius
                onTextChanged: dlg.errorText = ""
                onAccepted: acceptSplit()
            }

            Label {
                Layout.fillWidth: true
                visible: dlg.errorText !== ""
                text: dlg.errorText
                color: theme.colors.red
                wrapMode: Text.Wrap
                font.pixelSize: 12
                horizontalAlignment: Text.AlignLeft
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 4
                spacing: 10

                Item { Layout.fillWidth: true }

                ToolbarButton {
                    text: qsTr("Cancel")
                    onClicked: dlg.reject()
                }
                ToolbarButton {
                    objectName: "splitAcceptButton"
                    text: qsTr("Choose Folder…")
                    highlighted: true
                    enabled: !backend.empty
                    onClicked: acceptSplit()
                }
            }
        }
    }

    function acceptSplit() {
        var err = backend.validateSplit(dlg.mode, dlg.everyN, rangesField.text)
        if (err !== "") {
            dlg.errorText = err
            return
        }
        dlg.accept()
        dlg.splitConfirmed(dlg.mode, dlg.everyN, rangesField.text)
    }
}
