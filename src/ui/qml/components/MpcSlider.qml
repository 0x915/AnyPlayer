import QtQuick
import QtQuick.Controls
import "../theme/MpcTheme.js" as Mpc

Slider {
    id: root

    implicitHeight: 18
    focusPolicy: Qt.StrongFocus

    background: Rectangle {
        x: root.leftPadding
        y: root.topPadding + root.availableHeight / 2 - height / 2
        width: root.availableWidth
        height: 5
        color: Mpc.faceSunken
        border.width: 1
        border.color: Mpc.border

        Rectangle {
            width: root.visualPosition * parent.width
            height: parent.height
            color: "#8CB4E8"
        }
    }

    handle: Rectangle {
        x: root.leftPadding + root.visualPosition * (root.availableWidth - width)
        y: root.topPadding + root.availableHeight / 2 - height / 2
        width: 9
        height: 15
        color: Mpc.face
        border.width: 1
        border.color: Mpc.borderDark
    }
}
