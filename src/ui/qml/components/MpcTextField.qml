import QtQuick
import QtQuick.Controls
import "../theme/MpcTheme.js" as Mpc

TextField {
    id: root

    color: Mpc.text
    placeholderTextColor: Mpc.textDisabled
    font.pixelSize: Mpc.fontPx
    implicitHeight: app.hasTouch ? 36 : 28
    leftPadding: 8
    rightPadding: 8
    selectByMouse: app.hasPointer

    background: Rectangle {
        color: Mpc.lin("#161616")
        radius: app.ui.radius
        border.width: 1
        border.color: root.activeFocus ? Mpc.accent : Mpc.lin("#3A3A3A")
    }

    onActiveFocusChanged: app.setTextInputActive(activeFocus)

    Keys.onEscapePressed: {
        root.focus = false
        event.accepted = true
    }
}
