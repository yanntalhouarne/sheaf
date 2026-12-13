import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

Button {
    id: control
    property string hint: ""
    property color surfaceTint: "transparent"

    flat: !highlighted
    focusPolicy: Qt.NoFocus
    Material.roundedScale: theme.radius
    implicitHeight: 34
    leftPadding: 12
    rightPadding: 12
    topPadding: 0
    bottomPadding: 0

    ToolTip.visible: hovered && hint !== ""
    ToolTip.delay: 500
    ToolTip.text: hint

    background: Rectangle {
        radius: Math.min(6, theme.radius)
        color: {
            if (control.highlighted)
                return control.down ? Qt.darker(theme.accent, 1.12) : theme.accent
            if (control.down)
                return Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.14)
            if (control.hovered)
                return Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.09)
            return control.surfaceTint
        }
        border.width: control.highlighted ? 0 : 1
        border.color: control.hovered
            ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.22)
            : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.11)
        opacity: control.enabled ? 1.0 : 0.42
    }

    contentItem: Label {
        text: control.text
        font.pixelSize: 13
        font.weight: control.highlighted ? Font.DemiBold : Font.Medium
        color: control.highlighted ? theme.accentForeground : theme.foreground
        opacity: control.enabled ? 1.0 : 0.55
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
}
