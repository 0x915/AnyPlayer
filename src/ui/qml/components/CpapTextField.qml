import QtQuick
import QtQuick.Controls
import "../theme/Theme.js" as Theme

TextField {
    id: root

    color: Theme.text
    placeholderTextColor: Theme.textDim
    font.pixelSize: Theme.fontM
    selectByMouse: app.hasPointer
    implicitHeight: Theme.hitMin(app.hasTouch)
    leftPadding: Theme.spacingM
    rightPadding: Theme.spacingM

    background: Rectangle {
        radius: Theme.radiusM
        color: Theme.surfaceHigh
        border.width: (root.activeFocus || root.visualFocus) ? 2 : 1
        border.color: (root.activeFocus || root.visualFocus) ? Theme.focus : "#2E323A"
    }

    onActiveFocusChanged: app.setTextInputActive(activeFocus)

    Keys.onEscapePressed: {
        root.focus = false
        event.accepted = true
    }
}
