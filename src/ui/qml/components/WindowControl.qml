import QtQuick
import "../theme/MpcTheme.js" as Mpc

// 自绘标题栏按钮（最小化 / 最大化 / 关闭）
// 用 MouseArea 而不是 TapHandler：标题栏上还有拖动逻辑，
// 指针处理器之间容易抢占，MouseArea 更可靠。
Item {
    id: root

    property string glyph
    property bool danger: false

    signal clicked()

    implicitWidth: 46
    implicitHeight: 36

    Rectangle {
        anchors.fill: parent
        color: area.pressed
               ? (root.danger ? Mpc.lin("#A02015") : Mpc.facePressed)
               : (hover.hovered ? (root.danger ? Mpc.lin("#C42B1C") : Mpc.faceHover) : "transparent")

        Text {
            anchors.centerIn: parent
            text: root.glyph
            color: (hover.hovered && root.danger) ? Mpc.lin("#FFFFFF") : Mpc.text
            font.pixelSize: 13
            font.family: "Segoe UI Symbol"
        }
    }

    HoverHandler { id: hover }

    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.ArrowCursor
        onClicked: root.clicked()
    }
}
