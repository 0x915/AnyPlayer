import QtQuick
import QtQuick.Controls
import "../theme/MpcTheme.js" as Mpc

TextField {
    id: root

    color: Mpc.text
    placeholderTextColor: Mpc.textDisabled
    font.pixelSize: Mpc.fontPx
    implicitHeight: 24
    leftPadding: 4
    rightPadding: 4
    selectByMouse: app.hasPointer

    background: Rectangle {
        color: "#FFFFFF"
        border.width: 1
        border.color: root.activeFocus ? Mpc.highlight : "#7A7A7A"
    }

    onActiveFocusChanged: app.setTextInputActive(activeFocus)

    Keys.onEscapePressed: {
        root.focus = false
        event.accepted = true
    }
}
