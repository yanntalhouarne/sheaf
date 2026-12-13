import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import Sheaf 1.0

Dialog {
    id: dlg
    objectName: "signatureDialog"
    anchors.centerIn: Overlay.overlay
    modal: true
    focus: true
    padding: 24
    title: qsTr("Signatures")
    Material.roundedScale: theme.radius

    property bool rightToLeft: false
    property int tabIndex: 0 // 0 = Saved, 1 = Draw, 2 = Type
    property string inkColor: "#111827"
    property string errorText: ""

    signal signatureReady(string name)

    onOpened: {
        errorText = ""
        tabIndex = backend.signatures.signatures.length > 0 ? 0 : 1
        pad.clear()
        drawNameField.text = ""
        typeTextField.text = ""
        typeNameField.text = ""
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
        implicitWidth: 460
        implicitHeight: col.implicitHeight
        LayoutMirroring.enabled: dlg.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            id: col
            width: parent.width
            spacing: 14

            // Mode tabs: Saved | Draw | Type + Import Image button.
            RowLayout {
                Layout.fillWidth: true
                spacing: 6

                ToolbarButton {
                    text: qsTr("Saved")
                    highlighted: dlg.tabIndex === 0
                    onClicked: { dlg.tabIndex = 0; dlg.errorText = "" }
                }
                ToolbarButton {
                    text: qsTr("Draw")
                    highlighted: dlg.tabIndex === 1
                    onClicked: { dlg.tabIndex = 1; dlg.errorText = "" }
                }
                ToolbarButton {
                    text: qsTr("Type")
                    highlighted: dlg.tabIndex === 2
                    onClicked: {
                        dlg.tabIndex = 2
                        dlg.errorText = ""
                        typeTextField.forceActiveFocus()
                    }
                }

                Item { Layout.fillWidth: true }

                ToolbarButton {
                    text: qsTr("Import PNG…")
                    hint: qsTr("Import a scan or PNG and strip paper background")
                    onClicked: {
                        dlg.close()
                        backend.requestImportSignatureImage("")
                    }
                }
            }

            // ---- Tab 0: Saved library -------------------------------------
            ColumnLayout {
                Layout.fillWidth: true
                visible: dlg.tabIndex === 0
                spacing: 10

                ListView {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 200
                    clip: true
                    spacing: 8
                    visible: backend.signatures.signatures.length > 0
                    model: backend.signatures.signatures

                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                    delegate: Rectangle {
                        required property var modelData
                        width: ListView.view.width
                        height: 64
                        radius: Math.min(6, theme.radius)
                        readonly property bool active: backend.activeSignatureName === modelData.name
                        color: active
                            ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.14)
                            : Qt.tint(theme.background, Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.05))
                        border.width: active ? 2 : 1
                        border.color: active
                            ? theme.accent
                            : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.14)

                        RowLayout {
                            anchors.fill: parent
                            anchors.margins: 8
                            spacing: 12

                            Rectangle {
                                Layout.preferredWidth: 130
                                Layout.fillHeight: true
                                radius: Math.min(4, theme.radius)
                                color: "#ffffff"
                                clip: true

                                Image {
                                    anchors.fill: parent
                                    anchors.margins: 4
                                    fillMode: Image.PreserveAspectFit
                                    smooth: true
                                    source: "image://signatures/" + encodeURIComponent(modelData.name) + "?v=" + backend.signatures.revision
                                }
                            }

                            Label {
                                Layout.fillWidth: true
                                text: modelData.name
                                font.pixelSize: 13
                                font.weight: active ? Font.DemiBold : Font.Normal
                                elide: Text.ElideRight
                                horizontalAlignment: Text.AlignLeft
                            }

                            ToolbarButton {
                                text: qsTr("Use")
                                highlighted: active
                                onClicked: {
                                    backend.activeSignatureName = modelData.name
                                    dlg.accept()
                                    dlg.signatureReady(modelData.name)
                                }
                            }

                            ToolbarButton {
                                visible: !modelData.readOnly
                                text: "✕"
                                implicitWidth: 30
                                leftPadding: 0
                                rightPadding: 0
                                hint: qsTr("Delete saved signature")
                                onClicked: backend.signatures.removeSignature(modelData.name)
                            }
                        }

                        MouseArea {
                            anchors.fill: parent
                            z: -1
                            onClicked: {
                                backend.activeSignatureName = modelData.name
                                dlg.accept()
                                dlg.signatureReady(modelData.name)
                            }
                        }
                    }
                }

                Label {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 140
                    visible: backend.signatures.signatures.length === 0
                    text: qsTr("No saved signatures yet. Draw, type, or import one to reuse across PDFs.")
                    wrapMode: Text.Wrap
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.65)
                }
            }

            // ---- Tab 1: Freehand Draw pad ---------------------------------
            ColumnLayout {
                Layout.fillWidth: true
                visible: dlg.tabIndex === 1
                spacing: 10

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 165
                    radius: Math.min(6, theme.radius)
                    color: "#ffffff"
                    border.width: 1
                    border.color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.25)
                    clip: true

                    // Subtle baseline rule to guide natural signing.
                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        anchors.leftMargin: 24
                        anchors.rightMargin: 24
                        anchors.bottomMargin: 36
                        height: 1
                        color: "#d1d5db"
                    }

                    Label {
                        anchors.centerIn: parent
                        visible: pad.empty
                        text: qsTr("Sign here with mouse or trackpad")
                        font.pixelSize: 13
                        color: "#9ca3af"
                    }

                    SignaturePad {
                        id: pad
                        objectName: "signaturePad"
                        anchors.fill: parent
                        inkColor: dlg.inkColor
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.CrossCursor
                        onPressed: function(mouse) { pad.beginStroke(mouse.x, mouse.y) }
                        onPositionChanged: function(mouse) {
                            if (mouse.buttons & Qt.LeftButton)
                                pad.addPoint(mouse.x, mouse.y)
                        }
                        onReleased: pad.endStroke()
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    TextField {
                        id: drawNameField
                        Layout.fillWidth: true
                        placeholderText: qsTr("Signature name (e.g. Initials, Full)")
                        Material.roundedScale: theme.radius
                    }

                    // Ink color dots.
                    Repeater {
                        model: ["#111827", "#1d4ed8", "#b91c1c"]
                        delegate: Rectangle {
                            required property string modelData
                            Layout.preferredWidth: 22
                            Layout.preferredHeight: 22
                            radius: 11
                            color: modelData
                            border.width: dlg.inkColor === modelData ? 2 : 1
                            border.color: dlg.inkColor === modelData ? theme.accent : "#9ca3af"
                            MouseArea {
                                anchors.fill: parent
                                onClicked: dlg.inkColor = modelData
                            }
                        }
                    }

                    ToolbarButton {
                        text: qsTr("Clear")
                        enabled: !pad.empty
                        onClicked: pad.clear()
                    }
                }
            }

            // ---- Tab 2: Typed signature -----------------------------------
            ColumnLayout {
                Layout.fillWidth: true
                visible: dlg.tabIndex === 2
                spacing: 10

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 110
                    radius: Math.min(6, theme.radius)
                    color: "#ffffff"
                    border.width: 1
                    border.color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.25)

                    Label {
                        anchors.centerIn: parent
                        width: parent.width - 32
                        text: typeTextField.text.trim() !== "" ? typeTextField.text : qsTr("Your Signature")
                        font.family: "Serif"
                        font.pixelSize: 42
                        font.italic: true
                        color: typeTextField.text.trim() !== "" ? dlg.inkColor : "#9ca3af"
                        horizontalAlignment: Text.AlignHCenter
                        elide: Text.ElideRight
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    TextField {
                        id: typeTextField
                        objectName: "typeSignatureField"
                        Layout.fillWidth: true
                        placeholderText: qsTr("Type your name")
                        Material.roundedScale: theme.radius
                        onAccepted: dlg.saveTyped()
                    }

                    Repeater {
                        model: ["#111827", "#1d4ed8", "#b91c1c"]
                        delegate: Rectangle {
                            required property string modelData
                            Layout.preferredWidth: 22
                            Layout.preferredHeight: 22
                            radius: 11
                            color: modelData
                            border.width: dlg.inkColor === modelData ? 2 : 1
                            border.color: dlg.inkColor === modelData ? theme.accent : "#9ca3af"
                            MouseArea {
                                anchors.fill: parent
                                onClicked: dlg.inkColor = modelData
                            }
                        }
                    }
                }

                TextField {
                    id: typeNameField
                    Layout.fillWidth: true
                    placeholderText: qsTr("Label (optional)")
                    Material.roundedScale: theme.radius
                    onAccepted: dlg.saveTyped()
                }
            }

            Label {
                Layout.fillWidth: true
                visible: dlg.errorText !== ""
                text: dlg.errorText
                color: theme.colors.red
                font.pixelSize: 12
                wrapMode: Text.Wrap
            }

            // Dialog footer actions.
            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 4
                spacing: 8

                Item { Layout.fillWidth: true }

                ToolbarButton {
                    text: qsTr("Cancel")
                    onClicked: dlg.reject()
                }
                ToolbarButton {
                    visible: dlg.tabIndex === 1
                    text: qsTr("Save & Use")
                    highlighted: true
                    enabled: !pad.empty
                    onClicked: {
                        if (backend.saveDrawnSignature(drawNameField.text, pad)) {
                            dlg.accept()
                            dlg.signatureReady(backend.activeSignatureName)
                        }
                    }
                }
                ToolbarButton {
                    visible: dlg.tabIndex === 2
                    text: qsTr("Save & Use")
                    highlighted: true
                    enabled: typeTextField.text.trim() !== ""
                    onClicked: dlg.saveTyped()
                }
            }
        }
    }

    function saveTyped() {
        if (typeTextField.text.trim() === "")
            return
        if (backend.saveTypedSignature(typeNameField.text, typeTextField.text, dlg.inkColor)) {
            dlg.accept()
            dlg.signatureReady(backend.activeSignatureName)
        }
    }
}
