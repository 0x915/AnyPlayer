import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../theme/MpcTheme.js" as Mpc

// 与草稿对象双向绑定的复选框。
// model 为草稿 QtObject，key 为属性名；修改后调用 model.touch() 标记脏。
CheckBox {
    id: root

    property var draft
    property string key
    property bool readOnly: false

    font.pixelSize: Mpc.fontPx
    spacing: 8
    implicitHeight: app.hasTouch ? 36 : 24
    enabled: !readOnly

    // 使用 Binding 元素保持与草稿的同步（用户点击不会破坏绑定）
    Binding {
        id: bind
        target: root
        property: "checked"
        value: root.draft ? !!root.draft[root.key] : false
    }

    onToggled: {
        if (!root.draft || root.readOnly) return
        if (!!root.draft[root.key] !== checked) {
            root.draft[root.key] = checked
            root.draft.touch()
        }
    }

    contentItem: Text {
        text: root.text
        font: root.font
        color: root.enabled ? Mpc.text : Mpc.textDisabled
        leftPadding: root.indicator.width + root.spacing
        verticalAlignment: Text.AlignVCenter
        wrapMode: Text.WordWrap
    }

    indicator: Rectangle {
        x: 0
        y: (root.height - height) / 2
        width: 15
        height: 15
        radius: app.ui.radius
        color: root.checked ? Mpc.accent : Mpc.lin("#1A1A1A")
        border.width: 1
        border.color: root.activeFocus ? Mpc.accent : Mpc.lin("#4A4A4A")

        Text {
            anchors.centerIn: parent
            text: "✓"
            visible: root.checked
            color: Mpc.lin("#101010")
            font.pixelSize: 12
            font.bold: true
        }
    }
}
