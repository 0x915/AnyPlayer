import QtQuick
import QtQuick.Controls
import "../theme/Theme.js" as Theme

Button {
    id: root

    property bool primary: false

    focusPolicy: Qt.StrongFocus
    hoverEnabled: app.hasPointer
    implicitHeight: Theme.hitMin(app.hasTouch)
    implicitWidth: Math.max(implicitHeight, contentItem.implicitWidth + Theme.spacingL)
    font.pixelSize: Theme.fontM

    contentItem: Text {
        text: root.text
        color: root.enabled ? Theme.text : "#66F2F3F5"
        font: root.font
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    background: Rectangle {
        radius: Theme.radiusM
        color: {
            if (!root.enabled) return Theme.surface
            if (root.down) return Qt.lighter(base(), 1.25)
            if (root.hovered) return Qt.lighter(base(), 1.10)
            return base()
        }
        border.width: (root.visualFocus && app.focusVisible) ? 2 : 0
        border.color: Theme.focus

        function base() {
            return root.primary ? Theme.accent : Theme.surfaceHigh
        }
    }
}
