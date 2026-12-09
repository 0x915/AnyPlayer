import QtQuick
import QtQuick.Controls
import "../../theme/MpcTheme.js" as Mpc

// 与草稿对象双向绑定的滑块。
Slider {
    id: root

    property var draft
    property string key
    property bool readOnly: false

    implicitHeight: app.hasTouch ? 32 : 22
    focusPolicy: Qt.StrongFocus
    enabled: !readOnly

    Binding {
        target: root
        property: "value"
        value: root.draft ? Number(root.draft[root.key]) : 0
    }

    onMoved: {
        if (!root.draft || root.readOnly) return
        if (Number(root.draft[root.key]) !== value) {
            root.draft[root.key] = value
            root.draft.touch()
        }
    }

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
            color: root.enabled ? Mpc.accent : Mpc.textDisabled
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
