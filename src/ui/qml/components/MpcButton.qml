import QtQuick
import QtQuick.Controls
import "../theme/MpcTheme.js" as Mpc

// 经典 Windows 按钮：tool=true 时是工具栏扁平按钮
Button {
    id: root

    property bool tool: false
    property bool primaryAction: false
    property string toolTip

    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    Accessible.name: root.toolTip.length > 0 ? root.toolTip : root.text

    ToolTip.visible: root.hovered && root.toolTip.length > 0
    ToolTip.text: root.toolTip
    ToolTip.delay: 700
    implicitHeight: tool ? (app.hasTouch ? 44 : 26) : (app.hasTouch ? 40 : 24)
    implicitWidth: tool ? Math.max(app.hasTouch ? 44 : 28, contentItem.implicitWidth + 12)
                       : Math.max(76, contentItem.implicitWidth + 24)
    padding: tool ? 4 : 6
    font.pixelSize: Mpc.fontPx

    contentItem: Text {
        text: root.text
        color: root.enabled ? Mpc.text : Mpc.textDisabled
        font: root.font
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    background: Rectangle {
        color: {
            if (!root.enabled) return Mpc.face
            if (root.down) return Mpc.facePressed
            if (root.hovered && root.tool) return Mpc.faceHover
            if (root.hovered && !root.tool) return "#FAFAFA"
            return Mpc.face
        }
        border.width: root.tool ? 0 : 1
        border.color: root.down ? Mpc.borderDark : Mpc.border
        radius: 0
    }

    // 焦点框
    Rectangle {
        anchors.fill: parent
        anchors.margins: 2
        visible: root.visualFocus && app.focusVisible
        color: "transparent"
        border.width: 1
        border.color: Mpc.text
    }
}
