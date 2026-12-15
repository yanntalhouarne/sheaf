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

    // Thumbnail tile base width; zoomed with + / - / 0 in Pages mode.
    property int tileWidth: 210
    property int dragFromIndex: -1
    property int dragTargetIndex: -1
    property bool forceClosing: false
    property string pendingConfirmAction: ""

    readonly property bool dialogOpen: helpPopup.opened || compressDialog.opened || splitDialog.opened
        || confirmDialog.opened || goToPageDialog.opened || signatureDialog.opened
    readonly property bool typing: dialogOpen || readerView.searchFocused || readerView.editingStampText
    readonly property bool gridKeysEnabled: !typing && !backend.readMode
    readonly property bool readKeysEnabled: !typing && backend.readMode

    function formatBytes(bytes) {
        void translator.language
        const loc = Qt.locale()
        if (bytes < 1024)
            return qsTr("%1 B").arg(Number(bytes).toLocaleString(loc, 'f', 0))
        const kb = bytes / 1024.0
        if (kb < 1024.0)
            return qsTr("%1 KB").arg(Number(kb).toLocaleString(loc, 'f', kb < 10 ? 1 : 0))
        const mb = kb / 1024.0
        if (mb < 1024.0)
            return qsTr("%1 MB").arg(Number(mb).toLocaleString(loc, 'f', mb < 10 ? 2 : 1))
        return qsTr("%1 GB").arg(Number(mb / 1024.0).toLocaleString(loc, 'f', 2))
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

    // ---- Shared keyboard shortcuts (window-scoped) -------------------------

    Shortcut {
        sequence: "?"
        enabled: !compressDialog.opened && !splitDialog.opened && !confirmDialog.opened
            && !goToPageDialog.opened && !signatureDialog.opened && !readerView.searchFocused && !readerView.editingStampText
        onActivated: helpPopup.opened ? helpPopup.close() : helpPopup.open()
    }
    Shortcut {
        sequence: "Q"
        enabled: !win.typing
        onActivated: win.requestQuit()
    }
    Shortcut {
        sequence: "Ctrl+Q"
        enabled: !confirmDialog.opened
        onActivated: win.requestQuit()
    }
    Shortcut {
        sequence: "Tab"
        enabled: !win.typing && !backend.empty
        onActivated: backend.readMode = !backend.readMode
    }
    Shortcut {
        sequence: "O"
        enabled: !win.typing && !backend.busy
        onActivated: win.requestOpenReplacing()
    }
    Shortcut {
        sequence: "Ctrl+O"
        enabled: !win.dialogOpen && !backend.busy
        onActivated: win.requestOpenReplacing()
    }
    Shortcut {
        sequence: "A"
        enabled: !win.typing && !backend.busy
        onActivated: backend.addFilesDialog()
    }
    Shortcut {
        sequence: "Ctrl+F"
        enabled: !win.dialogOpen && !backend.empty
        onActivated: {
            if (!backend.readMode)
                backend.readMode = true
            readerView.openFind()
        }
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
        enabled: !win.dialogOpen && !readerView.searchFocused && backend.canUndo && !backend.busy
        onActivated: backend.undo()
    }
    Shortcut {
        sequences: [StandardKey.Redo]
        enabled: !win.dialogOpen && !readerView.searchFocused && backend.canRedo && !backend.busy
        onActivated: backend.redo()
    }
    Shortcut {
        sequence: "R"
        enabled: !win.typing && !backend.empty && !backend.busy
        onActivated: backend.rotateSelected(90)
    }
    Shortcut {
        sequence: "Shift+R"
        enabled: !win.typing && !backend.empty && !backend.busy
        onActivated: backend.rotateSelected(-90)
    }
    Shortcut {
        sequence: "G"
        enabled: !win.typing && !backend.empty
        onActivated: goToPageDialog.open()
    }
    Shortcut {
        sequence: "E"
        enabled: !win.typing && !backend.empty && !backend.busy
        onActivated: backend.requestExtractSelected()
    }
    Shortcut {
        sequence: "Shift+S"
        enabled: !win.typing && !backend.empty && !backend.busy
        onActivated: splitDialog.open()
    }
    Shortcut {
        sequence: "C"
        enabled: !win.typing && !backend.empty && !backend.busy
        onActivated: compressDialog.open()
    }

    // ---- Read mode shortcuts -----------------------------------------------

    Shortcut {
        sequence: "S"
        enabled: !win.typing && !backend.empty && !backend.busy
        onActivated: backend.signMode = !backend.signMode
    }
    Shortcut {
        sequences: ["Delete", "Backspace"]
        enabled: win.readKeysEnabled && backend.signMode && backend.selectedStampId >= 0
        onActivated: backend.deleteSelectedStamp()
    }
    Shortcut {
        sequence: "T"
        enabled: win.readKeysEnabled && !backend.empty
        onActivated: readerView.toggleOutline()
    }
    Shortcut {
        sequence: "F"
        enabled: win.readKeysEnabled && !backend.empty
        onActivated: readerView.toggleFitMode()
    }
    Shortcut {
        sequence: "Ctrl+C"
        enabled: !win.dialogOpen && !readerView.searchFocused && backend.readMode && !backend.empty
        onActivated: readerView.copySelectionOrPage()
    }
    Shortcut {
        sequence: "Ctrl+Shift+C"
        enabled: !win.dialogOpen && !backend.empty
        onActivated: backend.copyCurrentPageText()
    }
    Shortcut {
        sequences: ["Down", "J"]
        enabled: win.readKeysEnabled && !backend.empty
        onActivated: readerView.scrollBy(120)
    }
    Shortcut {
        sequences: ["Up", "K"]
        enabled: win.readKeysEnabled && !backend.empty
        onActivated: readerView.scrollBy(-120)
    }
    Shortcut {
        sequences: ["PgDown", "Space"]
        enabled: win.readKeysEnabled && !backend.empty
        onActivated: readerView.scrollPage(1)
    }
    Shortcut {
        sequences: ["PgUp", "Shift+Space"]
        enabled: win.readKeysEnabled && !backend.empty
        onActivated: readerView.scrollPage(-1)
    }
    Shortcut {
        sequences: ["Left", "H"]
        enabled: win.readKeysEnabled && !backend.empty
        onActivated: {
            if (readerView.canPanHorizontally)
                readerView.panBy(-120, 0)
            else
                backend.jumpToPage(Math.max(0, backend.currentIndex - 1))
        }
    }
    Shortcut {
        sequences: ["Right", "L"]
        enabled: win.readKeysEnabled && !backend.empty
        onActivated: {
            if (readerView.canPanHorizontally)
                readerView.panBy(120, 0)
            else
                backend.jumpToPage(Math.min(backend.pageCount - 1, backend.currentIndex + 1))
        }
    }
    Shortcut {
        sequence: "Escape"
        enabled: !win.dialogOpen && backend.readMode && !readerView.searchFocused && !readerView.editingStampText
        onActivated: {
            if (readerView.findOpen)
                readerView.closeFind()
            else if (backend.signMode && backend.activeStampTool !== "")
                backend.activeStampTool = ""
            else if (backend.signMode && backend.selectedStampId >= 0)
                backend.selectedStampId = -1
            else if (backend.signMode)
                backend.signMode = false
            else if (readerView.hasSelection)
                readerView.clearSelection()
            else
                backend.readMode = false
        }
    }

    // ---- Organize (Pages) mode shortcuts -----------------------------------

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
        sequences: ["Space", "Return"]
        enabled: win.gridKeysEnabled && !backend.empty
        onActivated: backend.readMode = true
    }
    Shortcut {
        sequences: ["Left", "H"]
        enabled: win.gridKeysEnabled && !backend.empty
        onActivated: {
            const step = win.rightToLeft ? 1 : -1
            backend.currentIndex = Math.max(0, Math.min(backend.pageCount - 1, backend.currentIndex + step))
        }
    }
    Shortcut {
        sequences: ["Right", "L"]
        enabled: win.gridKeysEnabled && !backend.empty
        onActivated: {
            const step = win.rightToLeft ? -1 : 1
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

    // ---- Zoom (works in both Pages and Read modes) -------------------------

    Shortcut {
        sequences: ["+", "=", "Ctrl++", "Ctrl+="]
        enabled: !win.typing && !backend.empty
        onActivated: {
            if (backend.readMode)
                readerView.zoomIn()
            else
                win.tileWidth = Math.min(340, win.tileWidth + 28)
        }
    }
    Shortcut {
        sequences: ["-", "Ctrl+-"]
        enabled: !win.typing && !backend.empty
        onActivated: {
            if (backend.readMode)
                readerView.zoomOut()
            else
                win.tileWidth = Math.max(140, win.tileWidth - 28)
        }
    }
    Shortcut {
        sequences: ["0", "Ctrl+0"]
        enabled: !win.typing && !backend.empty
        onActivated: {
            if (backend.readMode)
                readerView.resetZoom()
            else
                win.tileWidth = 210
        }
    }

    Connections {
        target: backend
        function onCurrentIndexChanged() {
            if (!backend.readMode && backend.currentIndex >= 0 && backend.currentIndex < grid.count)
                grid.positionViewAtIndex(backend.currentIndex, GridView.Contain)
        }
        function onPageJumpRequested(idx) {
            if (!backend.readMode && idx >= 0 && idx < grid.count)
                grid.positionViewAtIndex(idx, GridView.Contain)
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

                    // Left: Document identity + mode switcher.
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10

                        // Crisp Pages | Read mode toggle when a document is open.
                        Rectangle {
                            objectName: "modeSwitch"
                            visible: !backend.empty
                            Layout.preferredHeight: 34
                            Layout.preferredWidth: modeRow.implicitWidth + 6
                            radius: Math.min(6, theme.radius)
                            color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.07)
                            border.width: 1
                            border.color: win.dividerColor

                            RowLayout {
                                id: modeRow
                                anchors.centerIn: parent
                                spacing: 2

                                ToolbarButton {
                                    objectName: "pagesModeButton"
                                    implicitHeight: 28
                                    leftPadding: 10
                                    rightPadding: 10
                                    text: qsTr("Pages")
                                    hint: qsTr("Organize pages (Tab)")
                                    highlighted: !backend.readMode
                                    onClicked: backend.readMode = false
                                }
                                ToolbarButton {
                                    objectName: "readModeButton"
                                    implicitHeight: 28
                                    leftPadding: 10
                                    rightPadding: 10
                                    text: qsTr("Read")
                                    hint: qsTr("Read document (Tab)")
                                    highlighted: backend.readMode
                                    onClicked: backend.readMode = true
                                }
                            }
                        }

                        Label {
                            objectName: "headerTitle"
                            text: backend.empty ? "Sheaf" : backend.documentName
                            font.pixelSize: 15
                            font.weight: Font.DemiBold
                            elide: Text.ElideMiddle
                            Layout.maximumWidth: 220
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
                                const total = qsTr("%Ln pages", "", backend.pageCount)
                                if (!backend.readMode && backend.selectedCount > 0)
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

                    // Right: Context-aware actions.
                    ToolbarButton {
                        objectName: "signButton"
                        visible: !backend.empty && backend.readMode
                        text: qsTr("Sign")
                        hint: qsTr("Sign and fill PDF (S)")
                        highlighted: backend.signMode
                        onClicked: backend.signMode = !backend.signMode
                    }

                    ToolbarButton {
                        objectName: "outlineButton"
                        visible: !backend.empty && backend.readMode
                        text: qsTr("Outline")
                        hint: qsTr("Toggle table of contents (T)")
                        highlighted: readerView.outlineOpen
                        onClicked: readerView.toggleOutline()
                    }

                    ToolbarButton {
                        objectName: "findButton"
                        visible: !backend.empty && backend.readMode
                        text: qsTr("Find")
                        hint: qsTr("Find in document (Ctrl+F)")
                        highlighted: readerView.findOpen
                        onClicked: readerView.findOpen ? readerView.closeFind() : readerView.openFind()
                    }

                    ToolbarButton {
                        objectName: "addButton"
                        visible: backend.empty || !backend.readMode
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
                        visible: !backend.empty && !backend.readMode
                        text: qsTr("Extract")
                        hint: qsTr("Save selected pages as a new PDF (E)")
                        enabled: !backend.busy
                        onClicked: backend.requestExtractSelected()
                    }

                    ToolbarButton {
                        objectName: "splitButton"
                        visible: !backend.empty && !backend.readMode
                        text: qsTr("Split")
                        hint: qsTr("Split into multiple PDFs (Shift+S)")
                        enabled: !backend.busy
                        onClicked: splitDialog.open()
                    }

                    ToolbarButton {
                        objectName: "compressButton"
                        visible: !backend.empty && !backend.readMode
                        text: qsTr("Compress")
                        hint: qsTr("Save a compressed copy (C)")
                        enabled: !backend.busy
                        onClicked: compressDialog.open()
                    }

                    ToolbarButton {
                        objectName: "saveButton"
                        visible: !backend.empty && (!backend.readMode || backend.dirty)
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

            // Main workspace: Empty (0) | Pages Grid (1) | Reader (2).
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true

                StackLayout {
                    anchors.fill: parent
                    currentIndex: backend.empty ? 0 : (backend.readMode ? 2 : 1)

                    // 0: Empty landing state.
                    Item {
                        ColumnLayout {
                            id: emptyState
                            objectName: "emptyState"
                            anchors.centerIn: parent
                            width: Math.min(parent.width - 64, 480)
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
                                text: qsTr("Read, search, merge, reorder, rotate, split, extract, and compress PDFs locally. Originals are never overwritten.")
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
                    }

                    // 1: Organize page thumbnail grid.
                    Item {
                        GridView {
                            id: grid
                            objectName: "pageGrid"
                            anchors.fill: parent
                            anchors.margins: 12
                            clip: true
                            boundsBehavior: Flickable.StopAtBounds
                            model: backend.pages

                            readonly property int columns: Math.max(1, Math.floor(Math.max(1, width) / win.tileWidth))
                            cellWidth: Math.floor(Math.max(win.tileWidth, width) / columns)
                            cellHeight: Math.round(cellWidth * 1.28)

                            ScrollBar.vertical: ScrollBar {
                                policy: ScrollBar.AsNeeded
                            }

                            PinchHandler {
                                id: gridPinchHandler
                                objectName: "gridPinchHandler"
                                target: null
                                acceptedDevices: PointerDevice.TouchPad | PointerDevice.TouchScreen | PointerDevice.Mouse
                                xAxis.enabled: false
                                yAxis.enabled: false
                                rotationAxis.enabled: false
                                onScaleChanged: function(delta) {
                                    if (delta > 0 && isFinite(delta))
                                        win.tileWidth = Math.max(140, Math.min(340, Math.round(win.tileWidth * delta)))
                                }
                            }

                            WheelHandler {
                                id: gridZoomWheelHandler
                                objectName: "gridZoomWheelHandler"
                                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                                acceptedModifiers: Qt.ControlModifier
                                target: null
                                onWheel: function(event) {
                                    let step = 0
                                    if (event.pixelDelta.y !== 0)
                                        step = event.pixelDelta.y / 240.0
                                    else if (event.angleDelta.y !== 0)
                                        step = (event.angleDelta.y / 120.0) * 0.14
                                    if (step !== 0) {
                                        const factor = Math.pow(2.0, Math.max(-0.5, Math.min(0.5, step)))
                                        win.tileWidth = Math.max(140, Math.min(340, Math.round(win.tileWidth * factor)))
                                        event.accepted = true
                                    }
                                }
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
                                    backend.readMode = true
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
                                    const localPt = grid.mapFromItem(null, sceneX, sceneY)
                                    const hit = grid.indexAt(localPt.x + grid.contentX, localPt.y + grid.contentY)
                                    win.dragTargetIndex = hit >= 0 ? hit : fromIdx
                                }
                                onDragDropped: function(fromIdx, sceneX, sceneY) {
                                    const localPt = grid.mapFromItem(null, sceneX, sceneY)
                                    const hit = grid.indexAt(localPt.x + grid.contentX, localPt.y + grid.contentY)
                                    win.clearDragState()
                                    if (hit >= 0 && hit !== fromIdx)
                                        backend.movePage(fromIdx, hit)
                                }
                                onDragCanceled: win.clearDragState()
                            }
                        }
                    }

                    // 2: Continuous PDF reader.
                    ReaderView {
                        id: readerView
                        objectName: "readerView"
                        rightToLeft: win.rightToLeft
                        onOpenSignatureLibraryRequested: signatureDialog.open()
                    }
                }

                // External file drag-and-drop overlay (works in every mode).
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
                Layout.preferredHeight: 38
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
                            if (!backend.empty && backend.readMode)
                                return qsTr("Ctrl+F find · Drag text + Ctrl+C copy · G jump · T outline · Tab pages")
                            if (!backend.empty && backend.selectedCount > 0)
                                return qsTr("R rotate · [ ] move · D duplicate · E extract · Del remove · Esc clear")
                            if (!backend.empty)
                                return qsTr("Tab read · X select · R rotate · [ ] reorder · Drag tiles to rearrange")
                            return qsTr("Ready")
                        }
                        font.pixelSize: 12
                        color: backend.statusIsError ? theme.colors.red : win.mutedInk
                        elide: Text.ElideRight
                        horizontalAlignment: Text.AlignLeft
                    }

                    // Clickable page indicator (opens Go-to-page dialog).
                    ToolbarButton {
                        objectName: "pageJumpButton"
                        visible: !backend.empty && backend.readMode
                        implicitHeight: 26
                        leftPadding: 10
                        rightPadding: 10
                        text: {
                            void translator.language
                            const cur = Number(Math.max(1, backend.currentIndex + 1)).toLocaleString(Qt.locale(), 'f', 0)
                            const tot = Number(backend.pageCount).toLocaleString(Qt.locale(), 'f', 0)
                            return qsTr("Page %1 / %2").arg(cur).arg(tot)
                        }
                        hint: qsTr("Jump to page (G)")
                        onClicked: goToPageDialog.open()
                    }

                    // Focused page physical dimensions (Pages mode).
                    Label {
                        visible: !backend.empty && !backend.readMode && backend.currentWidthPt > 0
                        text: {
                            void translator.language
                            const loc = Qt.locale()
                            const mmW = Number(backend.currentWidthPt * 25.4 / 72.0).toLocaleString(loc, 'f', 0)
                            const mmH = Number(backend.currentHeightPt * 25.4 / 72.0).toLocaleString(loc, 'f', 0)
                            return qsTr("%1 × %2 mm").arg(mmW).arg(mmH)
                        }
                        font.pixelSize: 12
                        color: win.mutedInk
                    }

                    // Fit mode toggle (Read mode).
                    ToolbarButton {
                        visible: !backend.empty && backend.readMode
                        implicitHeight: 26
                        leftPadding: 10
                        rightPadding: 10
                        text: readerView.fitMode === "page" ? qsTr("Fit page") : qsTr("Fit width")
                        hint: qsTr("Toggle fit width / fit page (F)")
                        onClicked: readerView.toggleFitMode()
                    }

                    // Zoom percent readout (Read mode).
                    Label {
                        visible: !backend.empty && backend.readMode
                        text: {
                            void translator.language
                            return Number(readerView.effectiveZoomPercent).toLocaleString(Qt.locale(), 'f', 0) + "%"
                        }
                        font.pixelSize: 12
                        color: win.mutedInk
                    }

                    // Compact zoom controls (both modes).
                    RowLayout {
                        visible: !backend.empty
                        spacing: 4

                        ToolbarButton {
                            text: "−"
                            hint: backend.readMode ? qsTr("Zoom out (-)") : qsTr("Smaller thumbnails (-)")
                            implicitWidth: 26
                            implicitHeight: 26
                            leftPadding: 0
                            rightPadding: 0
                            enabled: backend.readMode ? readerView.effectiveZoomPercent > 40 : win.tileWidth > 140
                            onClicked: {
                                if (backend.readMode)
                                    readerView.zoomOut()
                                else
                                    win.tileWidth = Math.max(140, win.tileWidth - 28)
                            }
                        }
                        ToolbarButton {
                            text: "+"
                            hint: backend.readMode ? qsTr("Zoom in (+)") : qsTr("Larger thumbnails (+)")
                            implicitWidth: 26
                            implicitHeight: 26
                            leftPadding: 0
                            rightPadding: 0
                            enabled: backend.readMode ? readerView.effectiveZoomPercent < 400 : win.tileWidth < 340
                            onClicked: {
                                if (backend.readMode)
                                    readerView.zoomIn()
                                else
                                    win.tileWidth = Math.min(340, win.tileWidth + 28)
                            }
                        }
                    }
                }
            }
        }
    }

    // ---- Dialogs & popups --------------------------------------------------

    SignatureDialog {
        id: signatureDialog
        rightToLeft: win.rightToLeft
        onSignatureReady: function(name) {
            backend.activeSignatureName = name
            backend.activeStampTool = "signature"
        }
    }

    GoToPageDialog {
        id: goToPageDialog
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
            const action = win.pendingConfirmAction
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
