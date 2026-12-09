import QtQuick
import QtQuick.Controls
import "../theme/MpcTheme.js" as Mpc

// 工具栏图标按钮（SVG 单色图标）
Button {
    id: root

    property string iconSource
    property string toolTip
    property bool active: false

    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    implicitWidth: app.hasTouch ? 44 : Mpc.toolSize
    implicitHeight: app.hasTouch ? 44 : Mpc.toolSize
    padding: 0
    Accessible.name: root.toolTip.length > 0 ? root.toolTip : ""

    ToolTip.visible: root.hovered && root.toolTip.length > 0
    ToolTip.text: root.toolTip
    ToolTip.delay: 700

    contentItem: Image {
        source: root.iconSource
        sourceSize.width: 64
        sourceSize.height: 64
        fillMode: Image.PreserveAspectFit
        opacity: root.enabled ? (root.hovered ? 1.0 : 0.86) : 0.3
    }

    background: Rectangle {
        radius: app.ui.radius
        color: {
            if (root.down) return Mpc.facePressed
            if (root.hovered) return Mpc.faceHover
            if (root.active) return Mpc.lin("#22364D")
            return "transparent"
        }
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
