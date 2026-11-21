import QtQuick
import QtQuick.Controls
import "../theme/MpcTheme.js" as Mpc

Slider {
    id: root

    from: 0
    to: Math.max(1, app.player.durationMs)
    live: true
    focusPolicy: Qt.StrongFocus
    implicitHeight: 18

    Binding on value {
        when: !root.pressed
        value: app.player.positionMs
        restoreMode: Binding.RestoreNone
    }

    onMoved: {
        if (root.pressed)
            app.player.seekTo(value)
    }

    background: Rectangle {
        x: root.leftPadding
        y: root.topPadding + root.availableHeight / 2 - height / 2
        width: root.availableWidth
        height: 6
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

        Rectangle {
            anchors.fill: parent
            anchors.margins: 2
            visible: root.visualFocus && app.focusVisible
            color: "transparent"
            border.width: 1
            border.color: Mpc.text
        }
    }
}
