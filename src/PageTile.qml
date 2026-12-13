import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Item {
    id: tile

    required property int index
    required property int pageId
    required property int sourceId
    required property string sourceName
    required property int sourcePage
    required property int sourcePageNumber
    required property bool isImage
    required property int extraRotation
    required property real widthPt
    required property real aspect
    required property bool selected
    required property var stamps
    required property bool isCurrent
    required property bool showSourceTag
    required property int renderGeneration
    required property bool isDragTarget
    required property bool isBeingDragged

    signal activated(int index, int modifiers)
    signal previewRequested(int index)
    signal toggleSelection(int index)
    signal rotateClicked(int index, int delta)
    signal deleteClicked(int index)
    signal dragMoved(int fromIndex, real sceneX, real sceneY)
    signal dragDropped(int fromIndex, real sceneX, real sceneY)
    signal dragCanceled()

    readonly property color cardSurface: Qt.tint(
        theme.background,
        Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.045 : 0.065)
    )
    readonly property color borderMuted: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.14)
    readonly property color mutedInk: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.62)

    Rectangle {
        id: card
        anchors.fill: parent
        anchors.margins: 8
        radius: theme.radius
        opacity: tile.isBeingDragged ? 0.45 : 1.0
        color: tile.selected
            ? Qt.tint(tile.cardSurface, Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.14))
            : tile.cardSurface
        border.width: (tile.isCurrent || tile.selected) ? 2 : 1
        border.color: (tile.isCurrent || tile.selected)
            ? theme.accent
            : (cardHover.hovered ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.30) : tile.borderMuted)

        HoverHandler {
            id: cardHover
        }

        // Drop insertion bar when dragging another page over this slot.
        Rectangle {
            visible: tile.isDragTarget
            width: 3
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            anchors.margins: 4
            radius: 2
            color: theme.accent
            z: 5
        }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 10
            spacing: 8

            // Matte stage holding the rendered paper sheet.
            Item {
                id: stage
                Layout.fillWidth: true
                Layout.fillHeight: true

                readonly property real safeAspect: Math.max(0.35, Math.min(2.8, tile.aspect))
                readonly property real fitScale: Math.min(
                    Math.max(1, width - 8) / safeAspect,
                    Math.max(1, height - 8)
                )
                readonly property real sheetW: Math.max(24, Math.round(fitScale * safeAspect))
                readonly property real sheetH: Math.max(24, Math.round(fitScale))

                // Subtle drop-shadow under the paper sheet.
                Rectangle {
                    anchors.centerIn: paper
                    anchors.verticalCenterOffset: 2
                    width: paper.width
                    height: paper.height
                    radius: Math.min(3, theme.radius)
                    color: Qt.rgba(0, 0, 0, theme.light ? 0.14 : 0.45)
                }

                Rectangle {
                    id: paper
                    anchors.centerIn: parent
                    width: stage.sheetW
                    height: stage.sheetH
                    radius: Math.min(2, theme.radius)
                    color: "#ffffff"
                    clip: true

                    readonly property bool swapped: (tile.extraRotation % 180) !== 0

                    Image {
                        id: thumb
                        anchors.centerIn: parent
                        width: paper.swapped ? paper.height : paper.width
                        height: paper.swapped ? paper.width : paper.height
                        rotation: tile.extraRotation
                        asynchronous: true
                        cache: true
                        smooth: true
                        mipmap: true
                        fillMode: Image.PreserveAspectFit
                        sourceSize.width: 420
                        source: tile.sourceId > 0
                            ? ("image://pages/" + tile.renderGeneration + "/" + tile.sourceId + "/" + tile.sourcePage + "/420")
                            : ""
                    }

                    BusyIndicator {
                        anchors.centerIn: parent
                        width: 24
                        height: 24
                        running: thumb.status === Image.Loading
                        visible: running
                    }

                    // Show placed signatures/stamps on thumbnails as well.
                    Repeater {
                        model: tile.stamps || []
                        delegate: StampOverlay {
                            required property var modelData
                            pageIndex: tile.index
                            stampData: modelData
                            paperWidth: paper.width
                            paperHeight: paper.height
                            pageWidthPt: tile.widthPt
                            interactive: false
                        }
                    }
                }

                // Drag & click surface across the thumbnail stage.
                MouseArea {
                    id: dragArea
                    anchors.fill: parent
                    acceptedButtons: Qt.LeftButton
                    property point pressPos: Qt.point(0, 0)
                    property bool dragging: false

                    onPressed: function(mouse) {
                        pressPos = Qt.point(mouse.x, mouse.y)
                        dragging = false
                        preventStealing = false
                    }
                    onPositionChanged: function(mouse) {
                        if (!(mouse.buttons & Qt.LeftButton))
                            return
                        var dx = mouse.x - pressPos.x
                        var dy = mouse.y - pressPos.y
                        if (!dragging && (dx * dx + dy * dy) > 100) {
                            dragging = true
                            preventStealing = true
                        }
                        if (dragging) {
                            const pt = mapToItem(null, mouse.x, mouse.y)
                            tile.dragMoved(tile.index, pt.x, pt.y)
                        }
                    }
                    onReleased: function(mouse) {
                        if (dragging) {
                            const pt = mapToItem(null, mouse.x, mouse.y)
                            dragging = false
                            preventStealing = false
                            tile.dragDropped(tile.index, pt.x, pt.y)
                        } else {
                            tile.activated(tile.index, mouse.modifiers)
                        }
                    }
                    onCanceled: {
                        if (dragging) {
                            dragging = false
                            preventStealing = false
                            tile.dragCanceled()
                        }
                    }
                    onDoubleClicked: tile.previewRequested(tile.index)
                }

                // Top-left selection toggle badge.
                Rectangle {
                    id: selectPill
                    anchors.top: parent.top
                    anchors.left: parent.left
                    width: 24
                    height: 24
                    radius: Math.min(4, theme.radius)
                    visible: tile.selected || cardHover.hovered
                    color: tile.selected
                        ? theme.accent
                        : Qt.rgba(theme.background.r, theme.background.g, theme.background.b, 0.85)
                    border.width: 1
                    border.color: tile.selected ? theme.accent : tile.borderMuted

                    Label {
                        anchors.centerIn: parent
                        text: tile.selected ? "✓" : ""
                        font.pixelSize: 12
                        font.bold: true
                        color: theme.accentForeground
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: tile.toggleSelection(tile.index)
                    }
                }

                // Top-right rotation badge when rotated from original.
                Rectangle {
                    anchors.top: parent.top
                    anchors.right: parent.right
                    visible: tile.extraRotation !== 0
                    height: 22
                    width: rotLabel.implicitWidth + 12
                    radius: Math.min(4, theme.radius)
                    color: Qt.rgba(theme.background.r, theme.background.g, theme.background.b, 0.88)
                    border.width: 1
                    border.color: theme.accent

                    Label {
                        id: rotLabel
                        anchors.centerIn: parent
                        text: {
                            void translator.language
                            return tile.extraRotation.toLocaleString(Qt.locale(), 'f', 0) + "°"
                        }
                        font.pixelSize: 11
                        font.bold: true
                        color: theme.accent
                    }
                }

                // Floating quick actions along the bottom edge on hover.
                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 4
                    visible: cardHover.hovered && !dragArea.dragging
                    height: 28
                    width: hoverRow.implicitWidth + 8
                    radius: Math.min(4, theme.radius)
                    color: Qt.rgba(theme.background.r, theme.background.g, theme.background.b, 0.92)
                    border.width: 1
                    border.color: tile.borderMuted

                    RowLayout {
                        id: hoverRow
                        anchors.centerIn: parent
                        spacing: 2

                        ToolButton {
                            implicitWidth: 26
                            implicitHeight: 24
                            focusPolicy: Qt.NoFocus
                            padding: 0
                            text: "↺"
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Rotate left")
                            onClicked: tile.rotateClicked(tile.index, -90)
                        }
                        ToolButton {
                            implicitWidth: 26
                            implicitHeight: 24
                            focusPolicy: Qt.NoFocus
                            padding: 0
                            text: "↻"
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Rotate right")
                            onClicked: tile.rotateClicked(tile.index, 90)
                        }
                        ToolButton {
                            implicitWidth: 26
                            implicitHeight: 24
                            focusPolicy: Qt.NoFocus
                            padding: 0
                            text: "⤢"
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Preview page")
                            onClicked: tile.previewRequested(tile.index)
                        }
                        ToolButton {
                            implicitWidth: 26
                            implicitHeight: 24
                            focusPolicy: Qt.NoFocus
                            padding: 0
                            text: "✕"
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Remove page")
                            onClicked: tile.deleteClicked(tile.index)
                        }
                    }
                }
            }

            // Footer: page number + optional source tag when merging multiple files.
            RowLayout {
                Layout.fillWidth: true
                spacing: 6

                Rectangle {
                    Layout.preferredHeight: 20
                    Layout.preferredWidth: Math.max(24, pageNumLabel.implicitWidth + 10)
                    radius: Math.min(4, theme.radius)
                    color: tile.isCurrent ? theme.accent : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.09)

                    Label {
                        id: pageNumLabel
                        anchors.centerIn: parent
                        text: {
                            void translator.language
                            return Number(tile.index + 1).toLocaleString(Qt.locale(), 'f', 0)
                        }
                        font.pixelSize: 11
                        font.bold: true
                        color: tile.isCurrent ? theme.accentForeground : theme.foreground
                    }
                }

                Label {
                    Layout.fillWidth: true
                    visible: tile.showSourceTag || tile.isImage
                    text: {
                        void translator.language
                        return tile.isImage
                            ? tile.sourceName
                            : qsTr("%1 · p.%2").arg(tile.sourceName).arg(Number(tile.sourcePageNumber).toLocaleString(Qt.locale(), 'f', 0))
                    }
                    font.pixelSize: 11
                    color: tile.mutedInk
                    elide: Text.ElideMiddle
                    horizontalAlignment: Text.AlignLeft
                }

                Item {
                    Layout.fillWidth: true
                    visible: !tile.showSourceTag && !tile.isImage
                }
            }
        }
    }
}
