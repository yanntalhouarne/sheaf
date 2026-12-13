import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

Item {
    id: root

    required property int pageIndex
    required property var stampData
    required property real paperWidth
    required property real paperHeight
    required property real pageWidthPt
    required property bool interactive

    signal textEditingActiveChanged(bool active)

    readonly property int stampId: stampData.id
    readonly property string kind: stampData.kind
    readonly property bool isSelected: interactive && backend.selectedStampId === stampId
    readonly property real ptScale: pageWidthPt > 0 ? (paperWidth / pageWidthPt) : 1.0

    property bool draggingMove: false
    property bool draggingResize: false
    property bool editingText: false
    property real draftX: stampData.x * paperWidth
    property real draftY: stampData.y * paperHeight
    property real draftW: stampData.w * paperWidth
    property real draftH: stampData.h * paperHeight

    onEditingTextChanged: root.textEditingActiveChanged(editingText)

    x: draggingMove ? draftX : (stampData.x * paperWidth)
    y: draggingMove ? draftY : (stampData.y * paperHeight)
    width: draggingResize ? draftW : (stampData.w * paperWidth)
    height: draggingResize ? draftH : (stampData.h * paperHeight)
    z: isSelected ? 20 : 8

    // Visual stamp content (signature PNG, checkmark, or text/date).
    Image {
        anchors.fill: parent
        visible: root.kind === "signature"
        fillMode: Image.PreserveAspectFit
        smooth: true
        mipmap: true
        source: root.kind === "signature"
            ? ("image://signatures/" + encodeURIComponent(root.stampData.signatureName) + "?v=" + backend.signatures.revision)
            : ""
    }

    Canvas {
        id: checkCanvas
        anchors.fill: parent
        visible: root.kind === "check"
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onVisibleChanged: if (visible) requestPaint()
        onPaint: {
            const ctx = getContext("2d")
            ctx.clearRect(0, 0, width, height)
            ctx.strokeStyle = root.stampData.colorHex || "#111827"
            ctx.lineWidth = Math.max(1.8, Math.min(5.0, Math.min(width, height) * 0.14))
            ctx.lineCap = "round"
            ctx.lineJoin = "round"
            ctx.beginPath()
            ctx.moveTo(width * 0.16, height * 0.54)
            ctx.lineTo(width * 0.42, height * 0.80)
            ctx.lineTo(width * 0.86, height * 0.22)
            ctx.stroke()
        }
    }

    Label {
        anchors.fill: parent
        visible: root.kind === "text" && !root.editingText
        text: root.stampData.text || ""
        color: root.stampData.colorHex || "#111827"
        font.family: "Sans Serif"
        font.pixelSize: Math.max(8, Math.round((root.stampData.fontSizePt || 13) * root.ptScale))
        verticalAlignment: Text.AlignVCenter
        horizontalAlignment: Text.AlignLeft
        wrapMode: Text.Wrap
    }

    TextInput {
        id: inlineEditor
        anchors.fill: parent
        visible: root.kind === "text" && root.editingText
        text: root.stampData.text || ""
        color: root.stampData.colorHex || "#111827"
        selectionColor: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.35)
        font.family: "Sans Serif"
        font.pixelSize: Math.max(8, Math.round((root.stampData.fontSizePt || 13) * root.ptScale))
        verticalAlignment: TextInput.AlignVCenter
        wrapMode: TextInput.Wrap
        onAccepted: commitEdit()
        onActiveFocusChanged: if (!activeFocus && root.editingText) commitEdit()
        Keys.onEscapePressed: {
            root.editingText = false
            focus = false
        }

        function commitEdit() {
            root.editingText = false
            focus = false
            backend.updateStampText(root.pageIndex, root.stampId, text)
        }
    }

    // Selection frame & direct-manipulation controls (only in Sign mode or on hover).
    Rectangle {
        anchors.fill: parent
        anchors.margins: -2
        visible: root.isSelected || (root.interactive && stampHover.hovered)
        color: root.isSelected ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.08) : "transparent"
        border.width: root.isSelected ? 1.5 : 1
        border.color: root.isSelected ? theme.accent : Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.55)
        radius: 2
    }

    HoverHandler {
        id: stampHover
    }

    // Move drag & click-to-select / double-click-to-edit.
    MouseArea {
        anchors.fill: parent
        visible: !root.editingText
        acceptedButtons: Qt.LeftButton
        cursorShape: root.interactive ? Qt.SizeAllCursor : Qt.PointingHandCursor
        property point pressGlobal: Qt.point(0, 0)
        property real startX: 0
        property real startY: 0

        onPressed: function(mouse) {
            if (!backend.signMode)
                backend.signMode = true
            backend.selectedStampId = root.stampId
            backend.currentIndex = root.pageIndex
            pressGlobal = mapToItem(root.parent, mouse.x, mouse.y)
            startX = root.x
            startY = root.y
            root.draftX = startX
            root.draftY = startY
            root.draggingMove = false
            preventStealing = true
        }
        onPositionChanged: function(mouse) {
            if (!(mouse.buttons & Qt.LeftButton) || !root.interactive)
                return
            const cur = mapToItem(root.parent, mouse.x, mouse.y)
            const dx = cur.x - pressGlobal.x
            const dy = cur.y - pressGlobal.y
            if (!root.draggingMove && (dx * dx + dy * dy) > 9)
                root.draggingMove = true
            if (root.draggingMove) {
                root.draftX = Math.max(0, Math.min(root.paperWidth - root.width, startX + dx))
                root.draftY = Math.max(0, Math.min(root.paperHeight - root.height, startY + dy))
            }
        }
        onReleased: {
            if (root.draggingMove) {
                const nx = root.draftX / Math.max(1, root.paperWidth)
                const ny = root.draftY / Math.max(1, root.paperHeight)
                root.draggingMove = false
                backend.moveStamp(root.pageIndex, root.stampId, nx, ny)
            }
            preventStealing = false
        }
        onCanceled: {
            root.draggingMove = false
            preventStealing = false
        }
        onDoubleClicked: {
            if (root.kind === "text") {
                inlineEditor.text = root.stampData.text || ""
                root.editingText = true
                inlineEditor.forceActiveFocus()
                inlineEditor.selectAll()
            }
        }
    }

    // Delete pill at top-right when selected.
    Rectangle {
        visible: root.isSelected && !root.editingText
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.rightMargin: -10
        anchors.topMargin: -10
        width: 20
        height: 20
        radius: 10
        color: theme.colors.red || "#f7768e"
        z: 30

        Label {
            anchors.centerIn: parent
            text: "✕"
            font.pixelSize: 10
            font.bold: true
            color: "#ffffff"
        }
        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: backend.removeStamp(root.pageIndex, root.stampId)
        }
    }

    // Bottom-right resize handle.
    Rectangle {
        visible: root.isSelected && !root.editingText
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.rightMargin: -6
        anchors.bottomMargin: -6
        width: 12
        height: 12
        radius: 3
        color: theme.accent
        border.width: 1
        border.color: theme.accentForeground
        z: 30

        MouseArea {
            anchors.fill: parent
            anchors.margins: -4
            cursorShape: Qt.SizeFDiagCursor
            property point pressPos: Qt.point(0, 0)
            property real startW: 0
            property real startH: 0

            onPressed: function(mouse) {
                pressPos = mapToItem(root.parent, mouse.x, mouse.y)
                startW = root.width
                startH = root.height
                root.draftW = startW
                root.draftH = startH
                root.draggingResize = true
                preventStealing = true
            }
            onPositionChanged: function(mouse) {
                if (!(mouse.buttons & Qt.LeftButton))
                    return
                const cur = mapToItem(root.parent, mouse.x, mouse.y)
                const dx = cur.x - pressPos.x
                const dy = cur.y - pressPos.y
                const minW = Math.max(20, root.paperWidth * 0.025)
                const nextW = Math.max(minW, Math.min(root.paperWidth - root.x, startW + dx))
                if (root.kind === "signature" || root.kind === "check") {
                    const ratio = startH / Math.max(1, startW)
                    root.draftW = nextW
                    root.draftH = Math.max(16, Math.min(root.paperHeight - root.y, nextW * ratio))
                } else {
                    root.draftW = nextW
                    root.draftH = Math.max(20, Math.min(root.paperHeight - root.y, startH + dy))
                }
            }
            onReleased: {
                const nw = root.draftW / Math.max(1, root.paperWidth)
                const nh = root.draftH / Math.max(1, root.paperHeight)
                const scaledPt = root.kind === "text"
                    ? Math.max(7.0, Math.min(48.0, (root.stampData.fontSizePt || 13) * (root.draftH / Math.max(1, startH))))
                    : 0.0
                root.draggingResize = false
                preventStealing = false
                backend.resizeStamp(root.pageIndex, root.stampId, nw, nh, scaledPt)
            }
            onCanceled: {
                root.draggingResize = false
                preventStealing = false
            }
        }
    }
}
