import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Item {
    id: reader

    property bool rightToLeft: false
    property bool findOpen: false
    property bool outlineOpen: false
    property bool editingStampText: false
    property string fitMode: "width" // "width" | "page" | "manual"
    property real zoomScale: 1.0
    property string settledFitMode: "width"
    property real settledZoomScale: 1.0
    readonly property real minZoom: 0.4
    readonly property real maxZoom: 4.0
    // Brisk 2D pan speed for Wayland trackpads (matches browsers under Omarchy's 0.4 scroll_factor).
    readonly property real trackpadPanMultiplier: 2.2
    readonly property real wheelPanStepPx: 140.0

    signal openSignatureLibraryRequested()

    // Active drag-box text selection (normalized [0..1] in displayed page coordinates).
    property int selectionPage: -1
    property real selX: 0
    property real selY: 0
    property real selW: 0
    property real selH: 0

    readonly property bool searchFocused: findOpen && findField.activeFocus
    readonly property bool hasSelection: selectionPage >= 0 && selW > 0.005 && selH > 0.005
    readonly property color barSurface: Qt.tint(
        theme.background,
        Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.04 : 0.055)
    )
    readonly property color dividerColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.12)
    readonly property color mutedInk: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.62)

    readonly property real baseWidthRef: Math.max(240, readerList.width - 48)
    readonly property bool canPanHorizontally: readerList.contentWidth > readerList.width + 2
    readonly property int effectiveZoomPercent: {
        if (fitMode === "manual")
            return Math.round(zoomScale * 100)
        if (fitMode === "page" && backend.currentHeightPt > 0 && readerList.height > 40) {
            const aspect = Math.max(0.35, Math.min(2.8, backend.currentWidthPt / backend.currentHeightPt))
            const fitPageW = Math.min(baseWidthRef, (readerList.height - 36) * aspect)
            return Math.max(10, Math.round((fitPageW / Math.max(1, baseWidthRef)) * 100))
        }
        return 100
    }

    property bool programmaticJump: false

    function openFind() {
        findOpen = true
        findField.forceActiveFocus()
        findField.selectAll()
    }

    function closeFind() {
        findOpen = false
        findField.focus = false
        backend.clearSearch()
    }

    function toggleOutline() {
        outlineOpen = !outlineOpen
    }

    function clearSelection() {
        selectionPage = -1
        selX = 0
        selY = 0
        selW = 0
        selH = 0
    }

    function copySelectionOrPage() {
        if (hasSelection) {
            backend.copyTextRegion(selectionPage, selX, selY, selW, selH)
            return true
        }
        return backend.copyCurrentPageText()
    }

    function syncSettledZoom() {
        zoomSettleTimer.stop()
        settledFitMode = fitMode
        settledZoomScale = zoomScale
    }

    function enterManualZoomFromCurrent() {
        if (fitMode !== "manual") {
            zoomScale = Math.max(minZoom, Math.min(maxZoom, effectiveZoomPercent / 100.0))
            fitMode = "manual"
        }
    }

    function minScrollY() {
        return readerList.originY - readerList.topMargin
    }

    function maxScrollY() {
        const minY = minScrollY()
        return Math.max(minY, readerList.originY + readerList.contentHeight + readerList.bottomMargin - readerList.height)
    }

    function maxScrollX() {
        return Math.max(0, readerList.contentWidth - readerList.width)
    }

    function panBy(dx, dy) {
        if (dx !== 0) {
            const maxX = maxScrollX()
            readerList.contentX = Math.max(0, Math.min(maxX, readerList.contentX + dx))
        }
        if (dy !== 0) {
            const minY = minScrollY()
            const maxY = maxScrollY()
            readerList.contentY = Math.max(minY, Math.min(maxY, readerList.contentY + dy))
        }
    }

    function zoomByFactor(factor, anchorX, anchorY, continuous) {
        if (!isFinite(factor) || factor <= 0)
            return
        const oldScale = fitMode === "manual"
            ? zoomScale
            : Math.max(minZoom, Math.min(maxZoom, effectiveZoomPercent / 100.0))
        const oldContentX = readerList.contentX
        const oldContentY = readerList.contentY
        const oldContentW = Math.max(readerList.width, readerList.contentWidth)
        const ax = (anchorX !== undefined && isFinite(anchorX)) ? anchorX : readerList.width * 0.5
        const ay = (anchorY !== undefined && isFinite(anchorY)) ? anchorY : readerList.height * 0.5

        // Anchor the exact page and vertical fraction under the pointer before resizing delegates.
        const probeY = oldContentY + ay
        let anchorIdx = readerList.indexAt(oldContentX + readerList.width * 0.5, probeY)
        if (anchorIdx < 0)
            anchorIdx = Math.max(0, Math.min(readerList.count - 1, backend.currentIndex))
        const oldItem = anchorIdx >= 0 ? readerList.itemAtIndex(anchorIdx) : null
        const hasAnchorItem = oldItem !== null && oldItem.height > 0
        const anchorFracY = hasAnchorItem
            ? Math.max(0.0, Math.min(1.0, (probeY - oldItem.y) / oldItem.height))
            : 0.0

        enterManualZoomFromCurrent()
        const nextScale = Math.max(minZoom, Math.min(maxZoom, zoomScale * factor))
        const appliedRatio = nextScale / Math.max(0.01, oldScale)
        zoomScale = nextScale

        // Lay out resized delegates synchronously so vertical anchoring never jumps.
        readerList.forceLayout()

        // Keep the spot under the cursor/pinch centroid anchored horizontally.
        const newContentW = Math.max(readerList.width, Math.round(baseWidthRef * nextScale) + 48)
        const oldCenterOffsetX = (oldContentX + ax) - oldContentW * 0.5
        const maxX = Math.max(0, newContentW - readerList.width)
        readerList.contentX = Math.max(0, Math.min(maxX, newContentW * 0.5 + oldCenterOffsetX * appliedRatio - ax))

        const minY = minScrollY()
        const maxY = maxScrollY()
        const newItem = anchorIdx >= 0 ? readerList.itemAtIndex(anchorIdx) : null
        if (hasAnchorItem && newItem !== null && newItem.height > 0) {
            const targetY = newItem.y + anchorFracY * newItem.height - ay
            readerList.contentY = Math.max(minY, Math.min(maxY, targetY))
        } else {
            readerList.contentY = Math.max(minY, Math.min(maxY, (oldContentY + ay) * appliedRatio - ay))
        }

        if (continuous)
            zoomSettleTimer.restart()
        else
            syncSettledZoom()
    }

    function zoomIn() {
        enterManualZoomFromCurrent()
        const target = Math.min(maxZoom, Math.round((zoomScale + 0.15) * 100) / 100)
        zoomByFactor(target / Math.max(0.01, zoomScale), readerList.width * 0.5, readerList.height * 0.5, false)
    }

    function zoomOut() {
        enterManualZoomFromCurrent()
        const target = Math.max(minZoom, Math.round((zoomScale - 0.15) * 100) / 100)
        zoomByFactor(target / Math.max(0.01, zoomScale), readerList.width * 0.5, readerList.height * 0.5, false)
    }

    function toggleFitMode() {
        fitMode = fitMode === "page" ? "width" : "page"
        zoomScale = 1.0
        readerList.contentX = 0
        syncSettledZoom()
    }

    function resetZoom() {
        fitMode = "width"
        zoomScale = 1.0
        readerList.contentX = 0
        syncSettledZoom()
    }

    function scrollBy(dy) {
        panBy(0, dy)
    }

    function scrollPage(direction) {
        panBy(0, direction * Math.max(180, readerList.height * 0.85))
    }

    function scrollToPage(idx) {
        if (idx < 0 || idx >= readerList.count)
            return
        programmaticJump = true
        readerList.positionViewAtIndex(idx, ListView.Beginning)
        jumpResetTimer.restart()
    }

    Timer {
        id: jumpResetTimer
        interval: 80
        onTriggered: reader.programmaticJump = false
    }

    // Re-rasterize Poppler pages only after a continuous pinch/scroll settles
    // so live trackpad zooming stays 60fps without re-render stutter.
    Timer {
        id: zoomSettleTimer
        interval: 160
        onTriggered: reader.syncSettledZoom()
    }

    Timer {
        id: searchDebounce
        interval: 160
        onTriggered: backend.startSearch(findField.text)
    }

    Connections {
        target: backend
        function onPageJumpRequested(idx) {
            if (backend.readMode)
                reader.scrollToPage(idx)
        }
        function onStateChanged() {
            reader.clearSelection()
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Collapsible Sign & Fill toolbar (S).
        Rectangle {
            id: signBar
            objectName: "signBar"
            Layout.fillWidth: true
            Layout.preferredHeight: 48
            visible: backend.signMode
            color: reader.barSurface

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                spacing: 8

                ToolbarButton {
                    objectName: "placeSigButton"
                    text: backend.activeSignatureName !== ""
                        ? qsTr("Signature: %1").arg(backend.activeSignatureName)
                        : qsTr("Add Signature…")
                    hint: qsTr("Click a page to place your signature")
                    highlighted: backend.activeStampTool === "signature"
                    onClicked: {
                        if (backend.activeSignatureName === "") {
                            reader.openSignatureLibraryRequested()
                        } else {
                            backend.activeStampTool = backend.activeStampTool === "signature" ? "" : "signature"
                        }
                    }
                }

                ToolbarButton {
                    objectName: "manageSigButton"
                    visible: backend.activeSignatureName !== ""
                    text: qsTr("Signatures…")
                    hint: qsTr("Draw, type, import, or switch saved signatures")
                    onClicked: reader.openSignatureLibraryRequested()
                }

                ToolbarButton {
                    objectName: "placeTextButton"
                    text: qsTr("+ Text")
                    hint: qsTr("Click a page to place editable text")
                    highlighted: backend.activeStampTool === "text"
                    onClicked: backend.activeStampTool = backend.activeStampTool === "text" ? "" : "text"
                }

                ToolbarButton {
                    objectName: "placeDateButton"
                    text: qsTr("+ Date")
                    hint: qsTr("Click a page to stamp today's date")
                    highlighted: backend.activeStampTool === "date"
                    onClicked: backend.activeStampTool = backend.activeStampTool === "date" ? "" : "date"
                }

                ToolbarButton {
                    objectName: "placeCheckButton"
                    text: qsTr("+ ✓")
                    hint: qsTr("Click a page to place a checkmark")
                    highlighted: backend.activeStampTool === "check"
                    onClicked: backend.activeStampTool = backend.activeStampTool === "check" ? "" : "check"
                }

                // Ink color swatches.
                RowLayout {
                    spacing: 6
                    Layout.leftMargin: 4
                    Repeater {
                        model: ["#111827", "#1d4ed8", "#b91c1c"]
                        delegate: Rectangle {
                            required property string modelData
                            Layout.preferredWidth: 18
                            Layout.preferredHeight: 18
                            radius: 9
                            color: modelData
                            border.width: backend.activeInkColor === modelData ? 2 : 1
                            border.color: backend.activeInkColor === modelData ? theme.accent : reader.dividerColor
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: backend.activeInkColor = modelData
                            }
                        }
                    }
                }

                Label {
                    Layout.fillWidth: true
                    text: backend.activeStampTool !== ""
                        ? qsTr("Click anywhere on a page to place")
                        : qsTr("Drag to move · Corner handle to resize · Double-click text to edit")
                    font.pixelSize: 12
                    color: backend.activeStampTool !== "" ? theme.accent : reader.mutedInk
                    elide: Text.ElideRight
                    horizontalAlignment: Text.AlignLeft
                }

                ToolbarButton {
                    text: qsTr("Done")
                    hint: "Esc"
                    onClicked: backend.signMode = false
                }
            }

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: reader.dividerColor
            }
        }

        // Collapsible Find bar (Ctrl+F).
        Rectangle {
            id: findBar
            objectName: "findBar"
            Layout.fillWidth: true
            Layout.preferredHeight: 56
            visible: reader.findOpen
            color: reader.barSurface

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                anchors.topMargin: 4
                anchors.bottomMargin: 4
                spacing: 8

                TextField {
                    id: findField
                    objectName: "findField"
                    Layout.preferredWidth: 280
                    Layout.fillWidth: true
                    Layout.maximumWidth: 420
                    placeholderText: qsTr("Find in document…")
                    Material.roundedScale: theme.radius
                    onTextChanged: searchDebounce.restart()
                    Keys.onEscapePressed: reader.closeFind()
                    Keys.onReturnPressed: function(event) {
                        searchDebounce.stop()
                        if (text.trim() !== backend.searchQuery)
                            backend.startSearch(text)
                        else if (event.modifiers & Qt.ShiftModifier)
                            backend.previousMatch()
                        else
                            backend.nextMatch()
                    }
                    Keys.onEnterPressed: function(event) {
                        searchDebounce.stop()
                        if (text.trim() !== backend.searchQuery)
                            backend.startSearch(text)
                        else if (event.modifiers & Qt.ShiftModifier)
                            backend.previousMatch()
                        else
                            backend.nextMatch()
                    }
                }

                Label {
                    objectName: "findStatusLabel"
                    text: {
                        void translator.language
                        if (backend.searching)
                            return qsTr("Searching…")
                        if (backend.searchQuery === "")
                            return ""
                        if (backend.searchMatchCount === 0)
                            return qsTr("No matches")
                        const cur = Number(backend.currentMatchIndex + 1).toLocaleString(Qt.locale(), 'f', 0)
                        const tot = Number(backend.searchMatchCount).toLocaleString(Qt.locale(), 'f', 0)
                        return qsTr("%1 / %2").arg(cur).arg(tot)
                    }
                    font.pixelSize: 12
                    color: (backend.searchQuery !== "" && !backend.searching && backend.searchMatchCount === 0)
                        ? theme.colors.red
                        : reader.mutedInk
                }

                ToolbarButton {
                    text: "↑"
                    hint: qsTr("Previous match (Shift+Enter)")
                    implicitWidth: 32
                    leftPadding: 0
                    rightPadding: 0
                    enabled: backend.searchMatchCount > 0
                    onClicked: backend.previousMatch()
                }
                ToolbarButton {
                    text: "↓"
                    hint: qsTr("Next match (Enter)")
                    implicitWidth: 32
                    leftPadding: 0
                    rightPadding: 0
                    enabled: backend.searchMatchCount > 0
                    onClicked: backend.nextMatch()
                }
                ToolbarButton {
                    text: "✕"
                    hint: qsTr("Close find bar (Esc)")
                    implicitWidth: 32
                    leftPadding: 0
                    rightPadding: 0
                    onClicked: reader.closeFind()
                }
            }

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: reader.dividerColor
            }
        }

        // Outline sidebar + Continuous page reader.
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            // Collapsible Table of Contents sidebar (T).
            Rectangle {
                id: outlinePane
                objectName: "outlinePane"
                Layout.preferredWidth: 260
                Layout.fillHeight: true
                visible: reader.outlineOpen
                color: reader.barSurface

                ColumnLayout {
                    anchors.fill: parent
                    spacing: 0

                    RowLayout {
                        Layout.fillWidth: true
                        Layout.margins: 12
                        spacing: 8

                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Outline")
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                            horizontalAlignment: Text.AlignLeft
                        }
                        ToolbarButton {
                            text: "✕"
                            implicitWidth: 28
                            implicitHeight: 26
                            leftPadding: 0
                            rightPadding: 0
                            onClicked: reader.outlineOpen = false
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 1
                        color: reader.dividerColor
                    }

                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true

                        ListView {
                            id: outlineList
                            anchors.fill: parent
                            anchors.margins: 8
                            clip: true
                            spacing: 2
                            visible: backend.hasOutline
                            model: backend.outline

                            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                            delegate: Rectangle {
                                required property int index
                                required property var modelData
                                width: outlineList.width
                                height: 34
                                radius: Math.min(4, theme.radius)
                                readonly property bool isActive: modelData.pageIndex === backend.currentIndex
                                color: isActive
                                    ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.16)
                                    : (outlineHover.hovered
                                        ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.07)
                                        : "transparent")

                                HoverHandler { id: outlineHover }

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 10 + Math.min(4, modelData.depth) * 14
                                    anchors.rightMargin: 10
                                    spacing: 8

                                    Label {
                                        Layout.fillWidth: true
                                        text: modelData.title
                                        font.pixelSize: 12
                                        font.weight: isActive ? Font.DemiBold : Font.Normal
                                        color: isActive ? theme.accent : theme.foreground
                                        elide: Text.ElideRight
                                        horizontalAlignment: Text.AlignLeft
                                    }

                                    Label {
                                        text: {
                                            void translator.language
                                            return Number(modelData.pageIndex + 1).toLocaleString(Qt.locale(), 'f', 0)
                                        }
                                        font.pixelSize: 11
                                        color: reader.mutedInk
                                    }
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    onClicked: backend.jumpToPage(modelData.pageIndex)
                                }
                            }
                        }

                        Label {
                            anchors.centerIn: parent
                            width: parent.width - 32
                            visible: !backend.hasOutline
                            text: qsTr("No outline in this document")
                            font.pixelSize: 12
                            color: reader.mutedInk
                            wrapMode: Text.Wrap
                            horizontalAlignment: Text.AlignHCenter
                        }
                    }
                }

                Rectangle {
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    anchors.right: parent.right
                    width: 1
                    color: reader.dividerColor
                }
            }

            // Continuous page viewport.
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true

                ListView {
                    id: readerList
                    objectName: "readerList"
                    anchors.fill: parent
                    clip: true
                    spacing: 20
                    topMargin: 20
                    bottomMargin: 28
                    cacheBuffer: 900
                    boundsBehavior: Flickable.StopAtBounds
                    flickableDirection: Flickable.AutoFlickDirection
                    // Let our dedicated 2D trackpad/wheel/pinch/middle-drag handlers own panning
                    // so left-click-drag cleanly selects text without fighting ListView flicks.
                    interactive: false
                    model: backend.pages

                    readonly property real maxRenderedW: {
                        const base = reader.baseWidthRef
                        return reader.fitMode === "manual" ? Math.round(base * reader.zoomScale) : base
                    }
                    contentWidth: Math.max(width, maxRenderedW + 48)
                    onContentWidthChanged: {
                        const maxX = reader.maxScrollX()
                        if (contentX > maxX)
                            contentX = maxX
                    }

                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                    ScrollBar.horizontal: ScrollBar {
                        policy: reader.canPanHorizontally ? ScrollBar.AlwaysOn : ScrollBar.AsNeeded
                    }

                    onContentYChanged: {
                        if (reader.programmaticJump || count === 0)
                            return
                        const hit = indexAt(contentX + width / 2, contentY + Math.min(height * 0.35, 220))
                        if (hit >= 0 && hit !== backend.currentIndex)
                            backend.currentIndex = hit
                    }

                    // Two-finger horizontal trackpad / tilt-wheel panning (non-blocking so diagonal
                    // events also flow to the vertical handler below for true 2D trackpad panning).
                    WheelHandler {
                        id: readerPanHorizHandler
                        objectName: "readerPanHorizHandler"
                        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                        acceptedModifiers: Qt.NoModifier
                        orientation: Qt.Horizontal
                        target: null
                        blocking: false
                        onWheel: function(event) {
                            const dx = event.pixelDelta.x !== 0
                                ? -event.pixelDelta.x * reader.trackpadPanMultiplier
                                : -(event.angleDelta.x / 120.0) * reader.wheelPanStepPx
                            if (dx !== 0)
                                reader.panBy(dx, 0)
                        }
                    }

                    // Two-finger vertical trackpad / mouse-wheel panning.
                    WheelHandler {
                        id: readerPanVertHandler
                        objectName: "readerPanVertHandler"
                        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                        acceptedModifiers: Qt.NoModifier
                        orientation: Qt.Vertical
                        target: null
                        blocking: false
                        onWheel: function(event) {
                            const dy = event.pixelDelta.y !== 0
                                ? -event.pixelDelta.y * reader.trackpadPanMultiplier
                                : -(event.angleDelta.y / 120.0) * reader.wheelPanStepPx
                            if (dy !== 0)
                                reader.panBy(0, dy)
                        }
                    }

                    // Shift+Wheel pans horizontally on standard vertical scroll wheels.
                    WheelHandler {
                        id: readerShiftPanVertHandler
                        objectName: "readerShiftPanVertHandler"
                        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                        acceptedModifiers: Qt.ShiftModifier
                        orientation: Qt.Vertical
                        target: null
                        blocking: false
                        onWheel: function(event) {
                            const dx = event.pixelDelta.y !== 0
                                ? -event.pixelDelta.y * reader.trackpadPanMultiplier
                                : -(event.angleDelta.y / 120.0) * reader.wheelPanStepPx
                            if (dx !== 0)
                                reader.panBy(dx, 0)
                        }
                    }

                    // Some compositors translate Shift+Wheel into a horizontal axis with Shift held.
                    WheelHandler {
                        id: readerShiftPanHorizHandler
                        objectName: "readerShiftPanHorizHandler"
                        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                        acceptedModifiers: Qt.ShiftModifier
                        orientation: Qt.Horizontal
                        target: null
                        blocking: false
                        onWheel: function(event) {
                            const dx = event.pixelDelta.x !== 0
                                ? -event.pixelDelta.x * reader.trackpadPanMultiplier
                                : -(event.angleDelta.x / 120.0) * reader.wheelPanStepPx
                            if (dx !== 0)
                                reader.panBy(dx, 0)
                        }
                    }

                    // Middle-click drag (or single-finger touchscreen drag) hand-pans in 2D.
                    DragHandler {
                        id: readerMiddlePanHandler
                        objectName: "readerMiddlePanHandler"
                        acceptedButtons: Qt.MiddleButton
                        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                        target: null
                        property real lastX: 0
                        property real lastY: 0
                        onActiveChanged: {
                            if (active) {
                                lastX = centroid.position.x
                                lastY = centroid.position.y
                            }
                        }
                        onCentroidChanged: {
                            if (active) {
                                const dx = lastX - centroid.position.x
                                const dy = lastY - centroid.position.y
                                lastX = centroid.position.x
                                lastY = centroid.position.y
                                reader.panBy(dx, dy)
                            }
                        }
                    }

                    DragHandler {
                        id: readerTouchPanHandler
                        objectName: "readerTouchPanHandler"
                        acceptedDevices: PointerDevice.TouchScreen
                        target: null
                        property real lastX: 0
                        property real lastY: 0
                        onActiveChanged: {
                            if (active) {
                                lastX = centroid.position.x
                                lastY = centroid.position.y
                            }
                        }
                        onCentroidChanged: {
                            if (active) {
                                const dx = lastX - centroid.position.x
                                const dy = lastY - centroid.position.y
                                lastX = centroid.position.x
                                lastY = centroid.position.y
                                reader.panBy(dx, dy)
                            }
                        }
                    }

                    // Native two-finger trackpad and touchscreen pinch-to-zoom.
                    PinchHandler {
                        id: readerPinchHandler
                        objectName: "readerPinchHandler"
                        target: null
                        acceptedDevices: PointerDevice.TouchPad | PointerDevice.TouchScreen | PointerDevice.Mouse
                        xAxis.enabled: false
                        yAxis.enabled: false
                        rotationAxis.enabled: false
                        onScaleChanged: function(delta) {
                            if (delta > 0 && isFinite(delta))
                                reader.zoomByFactor(delta, centroid.position.x, centroid.position.y, true)
                        }
                        onActiveChanged: {
                            if (!active)
                                reader.syncSettledZoom()
                        }
                    }

                    // Proportional Ctrl+Wheel / Ctrl+trackpad two-finger scroll zoom.
                    WheelHandler {
                        id: readerZoomWheelHandler
                        objectName: "readerZoomWheelHandler"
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
                                const clamped = Math.max(-0.5, Math.min(0.5, step))
                                const factor = Math.pow(2.0, clamped)
                                reader.zoomByFactor(factor, point.position.x, point.position.y, true)
                                event.accepted = true
                            }
                        }
                    }

                    delegate: Item {
                        id: pageItem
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

                        readonly property real safeAspect: Math.max(0.35, Math.min(2.8, aspect))
                        readonly property real availW: Math.max(200, readerList.width - 48)
                        readonly property real availH: Math.max(200, readerList.height - 44)
                        readonly property real paperW: {
                            if (reader.fitMode === "page")
                                return Math.max(120, Math.round(Math.min(availW, availH * safeAspect)))
                            if (reader.fitMode === "manual")
                                return Math.max(120, Math.round(availW * reader.zoomScale))
                            return Math.max(120, Math.round(availW))
                        }
                        readonly property real paperH: Math.max(120, Math.round(paperW / safeAspect))
                        readonly property real settledPaperW: {
                            if (reader.settledFitMode === "page")
                                return Math.max(120, Math.round(Math.min(availW, availH * safeAspect)))
                            if (reader.settledFitMode === "manual")
                                return Math.max(120, Math.round(availW * reader.settledZoomScale))
                            return Math.max(120, Math.round(availW))
                        }
                        readonly property int renderPx: Math.min(3200, Math.max(1000, Math.ceil(settledPaperW * 1.5 / 200) * 200))
                        readonly property bool swapped: (extraRotation % 180) !== 0
                        readonly property var pageMatches: backend.matchRectsByPage[String(index)] || []

                        width: Math.max(readerList.width, paperW + 48)
                        height: paperH

                        // Subtle drop shadow under the paper sheet.
                        Rectangle {
                            anchors.centerIn: paper
                            anchors.verticalCenterOffset: 3
                            width: paper.width
                            height: paper.height
                            radius: Math.min(2, theme.radius)
                            color: Qt.rgba(0, 0, 0, theme.light ? 0.16 : 0.45)
                        }

                        Rectangle {
                            id: paper
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 0
                            width: pageItem.paperW
                            height: pageItem.paperH
                            color: "#ffffff"
                            clip: true

                            Image {
                                id: pageImg
                                anchors.centerIn: parent
                                width: pageItem.swapped ? paper.height : paper.width
                                height: pageItem.swapped ? paper.width : paper.height
                                rotation: pageItem.extraRotation
                                asynchronous: true
                                retainWhileLoading: true
                                cache: true
                                smooth: true
                                mipmap: true
                                fillMode: Image.PreserveAspectFit
                                sourceSize.width: pageItem.renderPx
                                source: pageItem.sourceId > 0
                                    ? ("image://pages/" + backend.renderGeneration + "/" + pageItem.sourceId + "/" + pageItem.sourcePage + "/" + pageItem.renderPx)
                                    : ""
                            }

                            BusyIndicator {
                                anchors.centerIn: parent
                                running: pageImg.status === Image.Loading && pageImg.implicitWidth === 0
                                visible: running
                            }

                            // Search match highlights (normalized [0..1] display coords).
                            Repeater {
                                model: pageItem.pageMatches
                                delegate: Rectangle {
                                    required property var modelData
                                    x: modelData.x * paper.width - 2
                                    y: modelData.y * paper.height - 1
                                    width: modelData.w * paper.width + 4
                                    height: modelData.h * paper.height + 2
                                    radius: 2
                                    color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, modelData.active ? 0.42 : 0.22)
                                    border.width: modelData.active ? 2 : 0
                                    border.color: theme.accent
                                }
                            }

                            // Active drag-selection box for copying PDF text.
                            Rectangle {
                                id: selectionRect
                                visible: reader.selectionPage === pageItem.index && reader.hasSelection
                                x: reader.selX * paper.width
                                y: reader.selY * paper.height
                                width: reader.selW * paper.width
                                height: reader.selH * paper.height
                                color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.24)
                                border.width: 1
                                border.color: theme.accent
                            }

                            // Click-and-drag text selection (or click-to-place in Sign mode).
                            MouseArea {
                                id: selectArea
                                anchors.fill: parent
                                acceptedButtons: Qt.LeftButton
                                cursorShape: (backend.signMode && backend.activeStampTool !== "") ? Qt.CrossCursor : Qt.IBeamCursor
                                property point startPt: Qt.point(0, 0)
                                property bool dragging: false

                                onPressed: function(mouse) {
                                    backend.currentIndex = pageItem.index
                                    if (backend.signMode && backend.activeStampTool !== "") {
                                        const nx = mouse.x / Math.max(1, paper.width)
                                        const ny = mouse.y / Math.max(1, paper.height)
                                        backend.placeActiveToolAt(pageItem.index, nx, ny)
                                        return
                                    }
                                    if (backend.signMode)
                                        backend.selectedStampId = -1
                                    startPt = Qt.point(mouse.x, mouse.y)
                                    dragging = false
                                    preventStealing = false
                                }
                                onPositionChanged: function(mouse) {
                                    if (!(mouse.buttons & Qt.LeftButton) || (backend.signMode && backend.activeStampTool !== ""))
                                        return
                                    const dx = mouse.x - startPt.x
                                    const dy = mouse.y - startPt.y
                                    if (!dragging && (dx * dx + dy * dy) > 36) {
                                        dragging = true
                                        preventStealing = true
                                    }
                                    if (dragging) {
                                        const x0 = Math.max(0, Math.min(paper.width, Math.min(startPt.x, mouse.x)))
                                        const y0 = Math.max(0, Math.min(paper.height, Math.min(startPt.y, mouse.y)))
                                        const x1 = Math.max(0, Math.min(paper.width, Math.max(startPt.x, mouse.x)))
                                        const y1 = Math.max(0, Math.min(paper.height, Math.max(startPt.y, mouse.y)))
                                        reader.selectionPage = pageItem.index
                                        reader.selX = x0 / Math.max(1, paper.width)
                                        reader.selY = y0 / Math.max(1, paper.height)
                                        reader.selW = (x1 - x0) / Math.max(1, paper.width)
                                        reader.selH = (y1 - y0) / Math.max(1, paper.height)
                                    }
                                }
                                onReleased: {
                                    if (!dragging)
                                        reader.clearSelection()
                                    dragging = false
                                    preventStealing = false
                                }
                                onCanceled: {
                                    dragging = false
                                    preventStealing = false
                                }
                            }

                            // Placed signatures, text, dates, and checkmarks on this page.
                            Repeater {
                                model: pageItem.stamps || []
                                delegate: StampOverlay {
                                    required property var modelData
                                    pageIndex: pageItem.index
                                    stampData: modelData
                                    paperWidth: paper.width
                                    paperHeight: paper.height
                                    pageWidthPt: pageItem.widthPt
                                    interactive: backend.signMode
                                    onTextEditingActiveChanged: function(active) {
                                        reader.editingStampText = active
                                    }
                                }
                            }

                            // Floating Copy button anchored right beside the finished text selection.
                            ToolbarButton {
                                visible: reader.selectionPage === pageItem.index && reader.hasSelection && !selectArea.dragging
                                text: qsTr("Copy")
                                highlighted: true
                                implicitHeight: 28
                                leftPadding: 10
                                rightPadding: 10
                                x: Math.max(6, Math.min(paper.width - width - 6, (reader.selX + reader.selW) * paper.width - width))
                                y: {
                                    const below = (reader.selY + reader.selH) * paper.height + 6
                                    if (below + height <= paper.height - 6)
                                        return below
                                    return Math.max(6, reader.selY * paper.height - height - 6)
                                }
                                z: 10
                                onClicked: {
                                    reader.copySelectionOrPage()
                                    reader.clearSelection()
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
