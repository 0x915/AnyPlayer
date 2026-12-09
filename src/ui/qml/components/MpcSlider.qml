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
        height: 4
        radius: app.ui.radius
        color: Mpc.lin("#3A3A3A")

        Rectangle {
            width: root.visualPosition * parent.width
            height: parent.height
            radius: app.ui.radius
            color: Mpc.accent
        }
    }

    handle: Rectangle {
        x: root.leftPadding + root.visualPosition * (root.availableWidth - width)
        y: root.topPadding + root.availableHeight / 2 - height / 2
        width: 12
        height: 12
        radius: app.ui.radius
        color: root.pressed ? Mpc.accent : Mpc.lin("#E8E8E8")
        border.width: (root.visualFocus && app.focusVisible) ? 2 : 0
        border.color: Mpc.accent
    }
}
