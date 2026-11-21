import QtQuick
import QtQuick.Controls
import "../theme/MpcTheme.js" as Mpc

// 现代 MPC-HC 细进度条
Slider {
    id: root

    from: 0
    to: Math.max(1, app.player.durationMs)
    live: true
    focusPolicy: Qt.StrongFocus
    implicitHeight: 16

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
        height: root.hovered || root.pressed ? 6 : 4
        radius: 2
        color: "#3A3A3A"

        Rectangle {
            width: root.visualPosition * parent.width
            height: parent.height
            radius: 2
            color: Mpc.accent
        }
    }

    handle: Rectangle {
        x: root.leftPadding + root.visualPosition * (root.availableWidth - width)
        y: root.topPadding + root.availableHeight / 2 - height / 2
        width: root.pressed || root.hovered ? 13 : 10
        height: width
        radius: width / 2
        color: Mpc.accent
        visible: root.hovered || root.pressed
    }
}
