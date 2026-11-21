import QtQuick
import "../theme/MpcTheme.js" as Mpc

// 自绘标题栏按钮（最小化 / 最大化 / 关闭）
Item {
    id: root

    property string glyph
    property bool danger: false

    signal clicked()

    implicitWidth: 46
    implicitHeight: 36

    Rectangle {
        anchors.fill: parent
        color: hover.hovered
               ? (root.danger ? "#C42B1C" : Mpc.faceHover)
               : "transparent"

        Text {
            anchors.centerIn: parent
            text: root.glyph
            color: hover.hovered && root.danger ? "#FFFFFF" : Mpc.text
            font.pixelSize: 13
            font.family: "Segoe UI Symbol"
        }
    }

    HoverHandler { id: hover }

    TapHandler {
        onTapped: root.clicked()
    }
}
