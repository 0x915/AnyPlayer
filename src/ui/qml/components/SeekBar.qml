import QtQuick
import QtQuick.Controls
import "../theme/Theme.js" as Theme

Slider {
    id: root

    from: 0
    to: Math.max(1, app.player.durationMs)
    live: true
    focusPolicy: Qt.StrongFocus
    implicitHeight: Theme.hitMin(app.hasTouch)

    // 非拖动状态下跟随播放位置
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
        height: 4
        radius: 2
        color: Theme.surfaceHigh

        Rectangle {
            width: root.visualPosition * parent.width
            height: parent.height
            radius: 2
            color: Theme.accent
        }
    }

    handle: Rectangle {
        x: root.leftPadding + root.visualPosition * (root.availableWidth - width)
        y: root.topPadding + root.availableHeight / 2 - height / 2
        width: 16
        height: 16
        radius: 8
        color: Theme.accent
        border.width: (root.visualFocus && app.focusVisible) ? 2 : 0
        border.color: Theme.text
    }
}
