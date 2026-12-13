import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Popup {
    id: preview
    objectName: "previewOverlay"
    parent: Overlay.overlay
    x: 0
    y: 0
    width: parent ? parent.width : 960
    height: parent ? parent.height : 680
    modal: true
    focus: true
    padding: 0
    closePolicy: Popup.CloseOnEscape

    property bool rightToLeft: false

    background: Rectangle {
        color: Qt.rgba(theme.background.r, theme.background.g, theme.background.b, 0.94)
    }

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: preview.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 20
            spacing: 14

            // Top bar inside full-page preview.
            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                Label {
                    Layout.fillWidth: true
                    text: {
                        void translator.language
                        if (backend.pageCount === 0)
                            return ""
                        const cur = Number(backend.currentIndex + 1).toLocaleString(Qt.locale(), 'f', 0)
                        const tot = Number(backend.pageCount).toLocaleString(Qt.locale(), 'f', 0)
                        return qsTr("Page %1 of %2 — %3").arg(cur).arg(tot).arg(backend.currentSourceName)
                    }
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                    elide: Text.ElideMiddle
                    horizontalAlignment: Text.AlignLeft
                }

                ToolbarButton {
                    text: qsTr("Rotate left")
                    hint: "Shift+R"
                    onClicked: backend.rotateSelected(-90)
                }
                ToolbarButton {
                    text: qsTr("Rotate right")
                    hint: "R"
                    onClicked: backend.rotateSelected(90)
                }
                ToolbarButton {
                    text: qsTr("Close")
                    hint: "Esc"
                    highlighted: true
                    onClicked: preview.close()
                }
            }

            // Centered high-resolution page stage.
            Item {
                id: previewStage
                Layout.fillWidth: true
                Layout.fillHeight: true

                readonly property real pageAspect: backend.currentHeightPt > 0
                    ? Math.max(0.35, Math.min(2.8, backend.currentWidthPt / backend.currentHeightPt))
                    : (612.0 / 792.0)
                readonly property real fitScale: Math.min(
                    Math.max(1, width - 96) / pageAspect,
                    Math.max(1, height - 24)
                )
                readonly property real paperW: Math.max(60, Math.round(fitScale * pageAspect))
                readonly property real paperH: Math.max(60, Math.round(fitScale))
                readonly property bool swapped: (backend.currentRotation % 180) !== 0

                MouseArea {
                    anchors.fill: parent
                    onClicked: preview.close()
                }

                Rectangle {
                    anchors.centerIn: paperBox
                    anchors.verticalCenterOffset: 4
                    width: paperBox.width
                    height: paperBox.height
                    radius: Math.min(3, theme.radius)
                    color: Qt.rgba(0, 0, 0, 0.35)
                }

                Rectangle {
                    id: paperBox
                    anchors.centerIn: parent
                    width: previewStage.paperW
                    height: previewStage.paperH
                    color: "#ffffff"
                    clip: true

                    Image {
                        id: hiResImage
                        anchors.centerIn: parent
                        width: previewStage.swapped ? paperBox.height : paperBox.width
                        height: previewStage.swapped ? paperBox.width : paperBox.height
                        rotation: backend.currentRotation
                        asynchronous: true
                        cache: true
                        smooth: true
                        mipmap: true
                        fillMode: Image.PreserveAspectFit
                        sourceSize.width: 1600
                        source: (preview.visible && backend.currentSourceId > 0)
                            ? ("image://pages/" + backend.renderGeneration + "/" + backend.currentSourceId + "/" + backend.currentSourcePage + "/1600")
                            : ""
                    }

                    BusyIndicator {
                        anchors.centerIn: parent
                        running: hiResImage.status === Image.Loading
                        visible: running
                    }

                    // Clicking the page itself does not dismiss the preview.
                    MouseArea {
                        anchors.fill: parent
                    }
                }

                ToolbarButton {
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    text: preview.rightToLeft ? "→" : "←"
                    enabled: backend.currentIndex > 0
                    onClicked: backend.currentIndex = backend.currentIndex - 1
                }

                ToolbarButton {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    text: preview.rightToLeft ? "←" : "→"
                    enabled: backend.currentIndex >= 0 && backend.currentIndex < backend.pageCount - 1
                    onClicked: backend.currentIndex = backend.currentIndex + 1
                }
            }
        }
    }
}
