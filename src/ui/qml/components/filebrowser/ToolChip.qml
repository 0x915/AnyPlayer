import QtQuick
import QtQuick.Controls
import "../../theme/MpcTheme.js" as Mpc

// 文件浏览器工具栏的小按钮（扁平、可显示「已启用」的强调色）。
Button {
    id: root

    property bool active: false
    property string toolTip

    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    implicitHeight: app.hasTouch ? 36 : 28
    implicitWidth: Math.max(app.hasTouch ? 40 : 30, contentItem.implicitWidth + 14)
    padding: 4
    font.pixelSize: Mpc.fontSmallPx
    Accessible.name: root.toolTip.length > 0 ? root.toolTip : root.text

    ToolTip.visible: root.hovered && root.toolTip.length > 0
    ToolTip.text: root.toolTip
    ToolTip.delay: 700

    contentItem: Text {
        text: root.text
        color: root.active ? Mpc.lin("#08131F") : (root.enabled ? Mpc.text : Mpc.textDisabled)
        font: root.font
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    background: Rectangle {
        radius: app.ui.radius
        color: root.active ? Mpc.accent : (root.hovered ? Mpc.faceHover : Mpc.lin("#242424"))
        border.width: 1
        border.color: root.active ? Mpc.accent : Mpc.border
    }
}
