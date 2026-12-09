import QtQuick
import QtQuick.Controls
import "../theme/MpcTheme.js" as Mpc

// 深色主题按钮：tool=true 时是工具栏扁平按钮
Button {
    id: root

    property bool tool: false
    property bool primaryAction: false
    property string toolTip

    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    Accessible.name: root.toolTip.length > 0 ? root.toolTip : root.text
    implicitHeight: app.hasTouch ? 40 : (tool ? 30 : 28)
    implicitWidth: tool ? Math.max(app.hasTouch ? 44 : 32, contentItem.implicitWidth + 16)
                       : Math.max(84, contentItem.implicitWidth + 28)
    padding: 4
    font.pixelSize: Mpc.fontPx

    ToolTip.visible: root.hovered && root.toolTip.length > 0
    ToolTip.text: root.toolTip
    ToolTip.delay: 700

    contentItem: Text {
        text: root.text
        color: root.enabled ? Mpc.text : Mpc.textDisabled
        font: root.font
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    background: Rectangle {
        radius: app.ui.radius
        color: {
            if (!root.enabled) return "transparent"
            if (root.down) return Mpc.facePressed
            if (root.hovered) return Mpc.faceHover
            return root.tool ? "transparent" : Mpc.lin("#2A2A2A")
        }
        border.width: root.tool ? 0 : 1
        border.color: root.tool ? "transparent" : Mpc.border
    }

    Rectangle {
        anchors.fill: parent
        anchors.margins: 2
        visible: root.visualFocus && app.focusVisible
        color: "transparent"
        radius: app.ui.radius
        border.width: 1
        border.color: Mpc.accent
    }
}
