import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1080
    height: 740
    minimumWidth: 680
    minimumHeight: 480
    visible: true
    color: theme.background
    title: {
        void translator.language
        if (backend.empty)
            return "Sheaf"
        return (backend.dirty ? "• " : "") + backend.documentName + " — Sheaf"
    }

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property color barSurface: Qt.tint(
        theme.background,
        Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.04 : 0.055)
    )
    readonly property color dividerColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.12)
    readonly property color mutedInk: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.62)

    // Thumbnail tile base width; zoomed with + / - / 0.
    property int tileWidth: 210
    property int dragFromIndex: -1
    property int dragTargetIndex: -1
    property bool forceClosing: false
    property string pendingConfirmAction: ""

    readonly property bool dialogOpen: helpPopup.opened || compressDialog.opened || splitDialog.opened || confirmDialog.opened
    readonly property bool gridKeysEnabled: !dialogOpen && !previewOverlay.opened

    function formatBytes(bytes) {
        void translator.language
        var loc = Qt.locale()
        if (bytes < 1024)
            return qsTr("%1 B").arg(bytes.toLocaleString(loc, 'f', 0))
        var kb = bytes / 1024.0
        if (kb < 1024.0)
            return qsTr("%1 KB").arg(kb.toLocaleString(loc, 'f', kb < 10 ? 1 : 0))
        var mb = kb / 1024.0
        if (mb < 1024.0)
            return qsTr("%1 MB").arg(mb.toLocaleString(loc, 'f', mb < 10 ? 2 : 1))
        return qsTr("%1 GB").arg((mb / 1024.0).toLocaleString(loc, 'f', 2))
    }

    function requestQuit() {
        if (backend.dirty) {
            win.pendingConfirmAction = "quit"
            confirmDialog.open()
        } else {
            win.forceClosing = true
            Qt.quit()
        }
    }

    function requestOpenReplacing() {
        if (backend.dirty) {
            win.pendingConfirmAction = "open"
            confirmDialog.open()
        } else {
            backend.openFilesDialog()
        }
    }

    function clearDragState() {
        win.dragFromIndex = -1
        win.dragTargetIndex = -1
    }

    onClosing: function(close) {
        if (backend.dirty && !win.forceClosing) {
            close.accepted = false
            win.pendingConfirmAction = "quit"
            confirmDialog.open()
        }
    }

    // ---- Keyboard shortcuts (window-scoped) --------------------------------

    Shortcut {
        sequence: "?"
        enabled: !compressDialog.opened && !splitDialog.opened && !confirmDialog.opened
        onActivated: helpPopup.opened ? helpPopup.close() : helpPopup.open()
    }
    Shortcut {
        sequence: "Q"
        enabled: win.gridKeysEnabled
        onActivated: win.requestQuit()
    }
    Shortcut {
        sequence: "Ctrl+Q"
        enabled: !confirmDialog.opened
        onActivated: win.requestQuit()
    }
    Shortcut {
        sequence: "O"
        enabled: win.gridKeysEnabled && !backend.busy
        onActivated: win.requestOpenReplacing()
    }
    Shortcut {
        sequence: "Ctrl+O"
        enabled: win.gridKeysEnabled && !backend.busy
        onActivated: win.requestOpenReplacing()
    }
    Shortcut {
        sequence: "A"
        enabled: win.gridKeysEnabled && !backend.busy
        onActivated: backend.addFilesDialog()
    }
    Shortcut {
        sequence: "Ctrl+S"
        enabled: !win.dialogOpen && !backend.empty && !backend.busy
        onActivated: backend.requestSave(false)
    }
    Shortcut {
        sequence: "Ctrl+Shift+S"
        enabled: !win.dialogOpen && !backend.empty && !backend.busy
        onActivated: backend.requestSaveAs(false)
    }
    Shortcut {
        sequences: [StandardKey.Undo]
        enabled: !win.dialogOpen && backend.canUndo && !backend.busy
        onActivated: backend.undo()
    }
    Shortcut {
        sequences: [StandardKey.Redo]
        enabled: !win.dialogOpen && backend.canRedo && !backend.busy
        onActivated: backend.redo()
    }
    Shortcut {
        sequence: "R"
        enabled: !win.dialogOpen && !backend.empty && !backend.busy
        onActivated: backend.rotateSelected(90)
    }
    Shortcut {
        sequence: "Shift+R"
        enabled: !win.dialogOpen && !backend.empty && !backend.busy
        onActivated: backend.rotateSelected(-90)
    }
    Shortcut {
        sequence: "D"
        enabled: win.gridKeysEnabled && !backend.empty && !backend.busy
        onActivated: backend.duplicateSelected()
    }
    Shortcut {
        sequences: ["Delete", "Backspace"]
        enabled: win.gridKeysEnabled && !backend.empty && !backend.busy
        onActivated: backend.deleteSelected()
    }
    Shortcut {
        sequence: "["
        enabled: win.gridKeysEnabled && backend.pageCount > 1 && !backend.busy
        onActivated: backend.moveSelectedBy(-1)
    }
    Shortcut {
        sequence: "]"
        enabled: win.gridKeysEnabled && backend.pageCount > 1 && !backend.busy
        onActivated: backend.moveSelectedBy(1)
    }
    Shortcut {
        sequence: "Shift+Left"
        enabled: win.gridKeysEnabled && backend.pageCount > 1 && !backend.busy
        onActivated: backend.moveSelectedBy(win.rightToLeft ? 1 : -1)
    }
    Shortcut {
        sequence: "Shift+Right"
        enabled: win.gridKeysEnabled && backend.pageCount > 1 && !backend.busy
        onActivated: backend.moveSelectedBy(win.rightToLeft ? -1 : 1)
    }
    Shortcut {
        sequence: "E"
        enabled: win.gridKeysEnabled && !backend.empty && !backend.busy
        onActivated: backend.requestExtractSelected()
    }
    Shortcut {
        sequence: "Shift+S"
        enabled: win.gridKeysEnabled && !backend.empty && !backend.busy
        onActivated: splitDialog.open()
    }
    Shortcut {
        sequence: "C"
        enabled: win.gridKeysEnabled && !backend.empty && !backend.busy
        onActivated: compressDialog.open()
    }
    Shortcut {
        sequence: "X"
        enabled: win.gridKeysEnabled && !backend.empty
        onActivated: backend.toggleSelect(backend.currentIndex)
    }
    Shortcut {
        sequence: "Ctrl+A"
        enabled: win.gridKeysEnabled && !backend.empty
        onActivated: backend.selectAll()
    }
    Shortcut {
        sequence: "Escape"
        enabled: win.gridKeysEnabled && backend.selectedCount > 0
        onActivated: backend.clearSelection()
    }
    Shortcut {
        sequence: "Space"
        enabled: !win.dialogOpen && !backend.empty
        onActivated: previewOverlay.opened ? previewOverlay.close() : previewOverlay.open()
    }
    Shortcut {
        sequence: "Return"
        enabled: win.gridKeysEnabled && !backend.empty
        onActivated: previewOverlay.open()
    }
    Shortcut {
        sequences: ["Left", "H"]
        enabled: !win.dialogOpen && !backend.empty
        onActivated: {
            var step = win.rightToLeft ? 1 : -1
            backend.currentIndex = Math.max(0, Math.min(backend.pageCount - 1, backend.currentIndex + step))
        }
    }
    Shortcut {
        sequences: ["Right", "L"]
        enabled: !win.dialogOpen && !backend.empty
        onActivated: {
            var step = win.rightToLeft ? -1 : 1
            backend.currentIndex = Math.max(0, Math.min(backend.pageCount - 1, backend.currentIndex + step))
        }
    }
    Shortcut {
        sequences: ["Up", "K"]
        enabled: win.gridKeysEnabled && !backend.empty
        onActivated: backend.currentIndex = Math.max(0, backend.currentIndex - grid.columns)
    }
    Shortcut {
        sequences: ["Down", "J"]
        enabled: win.gridKeysEnabled && !backend.empty
        onActivated: backend.currentIndex = Math.min(backend.pageCount - 1, backend.currentIndex + grid.columns)
    }
    Shortcut {
        sequences: ["+", "="]
        enabled: win.gridKeysEnabled && !backend.empty
        onActivated: win.tileWidth = Math.min(340, win.tileWidth + 28)
    }
    Shortcut {
        sequence: "-"
        enabled: win.gridKeysEnabled && !backend.empty
        onActivated: win.tileWidth = Math.max(140, win.tileWidth - 28)
    }
    Shortcut {
        sequence: "0"
        enabled: win.gridKeysEnabled && !backend.empty
        onActivated: win.tileWidth = 210
    }

    Connections {
        target: backend
        function onCurrentIndexChanged() {
            if (backend.currentIndex >= 0 && backend.currentIndex < grid.count)
                grid.positionViewAtIndex(backend.currentIndex, GridView.Contain)
        }
    }

    // ---- Window content (mirrored automatically for RTL languages) ---------

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // Top action bar.
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 54
                color: win.barSurface

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 16
                    spacing: 8

                    // Left: Document identity + page/selection summary.
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10

                        Label {
                            objectName: "headerTitle"
                            text: backend.empty ? "Sheaf" : backend.documentName
                            font.pixelSize: 15
                            font.weight: Font.DemiBold
                            elide: Text.ElideMiddle
                            Layout.maximumWidth: 260
                            horizontalAlignment: Text.AlignLeft
                        }

                        Rectangle {
                            visible: backend.dirty
                            Layout.preferredWidth: 8
                            Layout.preferredHeight: 8
                            radius: 4
                            color: theme.accent
                        }

                        Label {
                            objectName: "pageSummary"
                            visible: !backend.empty
                            Layout.fillWidth: true
                            text: {
                                void translator.language
                                var total = qsTr("%Ln pages", "", backend.pageCount)
                                if (backend.selectedCount > 0)
                                    return qsTr("%Ln selected", "", backend.selectedCount) + " · " + total
                                return total + " · " + win.formatBytes(backend.estimatedBytes)
                            }
                            font.pixelSize: 12
                            color: win.mutedInk
                            elide: Text.ElideRight
                            horizontalAlignment: Text.AlignLeft
                        }

                        Item {
                            Layout.fillWidth: true
                            visible: backend.empty
                        }
                    }

                    // Right: Single-row crisp actions.
                    ToolbarButton {
                        objectName: "addButton"
                        text: backend.empty ? qsTr("Open") : qsTr("Add")
                        hint: backend.empty ? qsTr("Open PDFs or images (O)") : qsTr("Add PDFs or images (A)")
                        enabled: !backend.busy
                        onClicked: backend.empty ? backend.openFilesDialog() : backend.addFilesDialog()
                    }

                    ToolbarButton {
                        objectName: "rotateButton"
                        visible: !backend.empty
                        text: qsTr("Rotate")
                        hint: qsTr("Rotate clockwise (R)")
                        enabled: !backend.busy
                        onClicked: backend.rotateSelected(90)
                    }

                    ToolbarButton {
                        objectName: "extractButton"
                        visible: !backend.empty
                        text: qsTr("Extract")
                        hint: qsTr("Save selected pages as a new PDF (E)")
                        enabled: !backend.busy
                        onClicked: backend.requestExtractSelected()
                    }

                    ToolbarButton {
                        objectName: "splitButton"
                        visible: !backend.empty
                        text: qsTr("Split")
                        hint: qsTr("Split into multiple PDFs (Shift+S)")
                        enabled: !backend.busy
                        onClicked: splitDialog.open()
                    }

                    ToolbarButton {
                        objectName: "compressButton"
                        visible: !backend.empty
                        text: qsTr("Compress")
                        hint: qsTr("Save a compressed copy (C)")
                        enabled: !backend.busy
                        onClicked: compressDialog.open()
                    }

                    ToolbarButton {
                        objectName: "saveButton"
                        visible: !backend.empty
                        text: qsTr("Save")
                        hint: qsTr("Save PDF (Ctrl+S)")
                        highlighted: backend.dirty
                        enabled: !backend.busy
                        onClicked: backend.requestSave(false)
                    }

                    ToolbarButton {
                        objectName: "helpButton"
                        text: "?"
                        hint: qsTr("Keyboard shortcuts (?)")
                        implicitWidth: 34
                        leftPadding: 0
                        rightPadding: 0
                        onClicked: helpPopup.opened ? helpPopup.close() : helpPopup.open()
                    }
                }

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 1
                    color: win.dividerColor
                }
            }

            // Main workspace: empty drop state or thumbnail grid.
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true

                // Empty landing state.
                ColumnLayout {
                    id: emptyState
                    objectName: "emptyState"
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 64, 480)
                    visible: backend.empty
                    spacing: 16

                    Image {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.preferredWidth: 72
                        Layout.preferredHeight: 72
                        source: "qrc:/sheaf.svg"
                        sourceSize.width: 144
                        sourceSize.height: 144
                        smooth: true
                    }

                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Drop PDFs or images here")
                        font.pixelSize: 24
                        font.weight: Font.DemiBold
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                    }

                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Merge, reorder, rotate, split, extract, and compress PDFs locally. Originals are never overwritten.")
                        font.pixelSize: 13
                        color: win.mutedInk
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                    }

                    ToolbarButton {
                        id: emptyOpenButton
                        objectName: "emptyOpenButton"
                        Layout.alignment: Qt.AlignHCenter
                        Layout.topMargin: 6
                        implicitHeight: 40
                        leftPadding: 20
                        rightPadding: 20
                        text: qsTr("Open PDFs or Images")
                        highlighted: true
                        onClicked: backend.openFilesDialog()
                    }

                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Press O to open · ? for shortcuts")
                        font.pixelSize: 12
                        color: win.mutedInk
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                    }
                }

                // Responsive page thumbnail grid.
                GridView {
                    id: grid
                    objectName: "pageGrid"
                    anchors.fill: parent
                    anchors.margins: 12
                    visible: !backend.empty
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    model: backend.pages

                    readonly property int columns: Math.max(1, Math.floor(Math.max(1, width) / win.tileWidth))
                    cellWidth: Math.floor(Math.max(win.tileWidth, width) / columns)
                    cellHeight: Math.round(cellWidth * 1.28)

                    ScrollBar.vertical: ScrollBar {
                        policy: ScrollBar.AsNeeded
                    }

                    delegate: PageTile {
                        width: grid.cellWidth
                        height: grid.cellHeight
                        isCurrent: backend.currentIndex === index
                        showSourceTag: backend.sourceFileCount > 1
                        renderGeneration: backend.renderGeneration
                        isBeingDragged: win.dragFromIndex === index
                        isDragTarget: win.dragFromIndex >= 0
                            && win.dragTargetIndex === index
                            && win.dragTargetIndex !== win.dragFromIndex

                        onActivated: function(idx, modifiers) {
                            if (modifiers & Qt.ShiftModifier) {
                                backend.selectRangeTo(idx)
                            } else if (modifiers & Qt.ControlModifier) {
                                backend.toggleSelect(idx)
                            } else {
                                backend.clearSelection()
                                backend.currentIndex = idx
                            }
                        }
                        onPreviewRequested: function(idx) {
                            backend.currentIndex = idx
                            previewOverlay.open()
                        }
                        onToggleSelection: function(idx) {
                            backend.toggleSelect(idx)
                        }
                        onRotateClicked: function(idx, delta) {
                            backend.rotateAt(idx, delta)
                        }
                        onDeleteClicked: function(idx) {
                            backend.deleteAt(idx)
                        }
                        onDragMoved: function(fromIdx, sceneX, sceneY) {
                            win.dragFromIndex = fromIdx
                            var localPt = grid.mapFromItem(null, sceneX, sceneY)
                            var hit = grid.indexAt(localPt.x + grid.contentX, localPt.y + grid.contentY)
                            win.dragTargetIndex = hit >= 0 ? hit : fromIdx
                        }
                        onDragDropped: function(fromIdx, sceneX, sceneY) {
                            var localPt = grid.mapFromItem(null, sceneX, sceneY)
                            var hit = grid.indexAt(localPt.x + grid.contentX, localPt.y + grid.contentY)
                            win.clearDragState()
                            if (hit >= 0 && hit !== fromIdx)
                                backend.movePage(fromIdx, hit)
                        }
                        onDragCanceled: win.clearDragState()
                    }
                }

                // External file drag-and-drop overlay (works both when empty and populated).
                DropArea {
                    id: dropArea
                    anchors.fill: parent
                    keys: ["text/uri-list"]
                    onDropped: function(drop) {
                        if (drop.hasUrls && drop.urls.length > 0) {
                            backend.openUrls(drop.urls, !backend.empty)
                            drop.acceptProposedAction()
                        }
                    }

                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: 12
                        visible: dropArea.containsDrag
                        radius: theme.radius
                        color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.14)
                        border.width: 2
                        border.color: theme.accent

                        Label {
                            anchors.centerIn: parent
                            text: backend.empty
                                ? qsTr("Drop to open PDFs or images")
                                : qsTr("Drop to append pages")
                            font.pixelSize: 18
                            font.weight: Font.DemiBold
                            color: theme.accent
                        }
                    }
                }
            }

            // Slim bottom status bar.
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 36
                color: win.barSurface

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    height: 1
                    color: win.dividerColor
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 16
                    spacing: 12

                    BusyIndicator {
                        Layout.preferredWidth: 18
                        Layout.preferredHeight: 18
                        running: backend.busy
                        visible: backend.busy
                    }

                    Label {
                        objectName: "statusLabel"
                        Layout.fillWidth: true
                        text: {
                            void translator.language
                            if (backend.busy)
                                return backend.busyText
                            if (backend.statusText !== "")
                                return backend.statusText
                            if (!backend.empty && backend.selectedCount > 0)
                                return qsTr("R rotate · [ ] move · D duplicate · E extract · Del remove · Esc clear")
                            if (!backend.empty)
                                return qsTr("Space preview · X select · R rotate · [ ] reorder · Drag tiles to rearrange")
                            return qsTr("Ready")
                        }
                        font.pixelSize: 12
                        color: backend.statusIsError ? theme.colors.red : win.mutedInk
                        elide: Text.ElideRight
                        horizontalAlignment: Text.AlignLeft
                    }

                    // Focused page physical dimensions.
                    Label {
                        visible: !backend.empty && backend.currentWidthPt > 0
                        text: {
                            void translator.language
                            var loc = Qt.locale()
                            var mmW = (backend.currentWidthPt * 25.4 / 72.0).toLocaleString(loc, 'f', 0)
                            var mmH = (backend.currentHeightPt * 25.4 / 72.0).toLocaleString(loc, 'f', 0)
                            return qsTr("%1 × %2 mm").arg(mmW).arg(mmH)
                        }
                        font.pixelSize: 12
                        color: win.mutedInk
                    }

                    // Compact grid zoom controls.
                    RowLayout {
                        visible: !backend.empty
                        spacing: 4

                        ToolbarButton {
                            text: "−"
                            hint: qsTr("Smaller thumbnails (-)")
                            implicitWidth: 26
                            implicitHeight: 24
                            leftPadding: 0
                            rightPadding: 0
                            enabled: win.tileWidth > 140
                            onClicked: win.tileWidth = Math.max(140, win.tileWidth - 28)
                        }
                        ToolbarButton {
                            text: "+"
                            hint: qsTr("Larger thumbnails (+)")
                            implicitWidth: 26
                            implicitHeight: 24
                            leftPadding: 0
                            rightPadding: 0
                            enabled: win.tileWidth < 340
                            onClicked: win.tileWidth = Math.min(340, win.tileWidth + 28)
                        }
                    }
                }
            }
        }
    }

    // ---- Overlays & dialogs ------------------------------------------------

    PreviewOverlay {
        id: previewOverlay
        rightToLeft: win.rightToLeft
    }

    CompressDialog {
        id: compressDialog
        rightToLeft: win.rightToLeft
        onCompressConfirmed: function(preset) {
            backend.requestCompress(preset)
        }
    }

    SplitDialog {
        id: splitDialog
        rightToLeft: win.rightToLeft
        onSplitConfirmed: function(mode, everyN, rangesSpec) {
            backend.requestSplit(mode, everyN, rangesSpec)
        }
    }

    ConfirmDialog {
        id: confirmDialog
        rightToLeft: win.rightToLeft
        onSaveChosen: {
            if (win.pendingConfirmAction === "quit")
                backend.requestSave(true)
            else
                backend.requestSave(false)
            win.pendingConfirmAction = ""
        }
        onDiscardChosen: {
            var action = win.pendingConfirmAction
            win.pendingConfirmAction = ""
            if (action === "quit") {
                win.forceClosing = true
                Qt.quit()
            } else if (action === "open") {
                backend.openFilesDialog()
            }
        }
    }

    HelpPopup {
        id: helpPopup
        rightToLeft: win.rightToLeft
    }
}
