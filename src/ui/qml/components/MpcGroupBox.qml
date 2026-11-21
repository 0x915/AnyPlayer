import QtQuick
import "../theme/MpcTheme.js" as Mpc

// 经典分组框：标题切断边框
Rectangle {
    id: root

    property string title
    default property alias content: inner.data

    color: "transparent"
    border.width: 1
    border.color: Mpc.border
    implicitHeight: inner.implicitHeight + 26

    Rectangle {
        id: labelBackground
        x: 8
        y: -8
        width: label.width + 6
        height: label.height
        color: Mpc.face

        Text {
            id: label
            anchors.centerIn: parent
            text: root.title
            color: Mpc.text
            font.pixelSize: Mpc.fontPx
        }
    }

    Column {
        id: inner
        anchors.fill: parent
        anchors.leftMargin: 10
        anchors.rightMargin: 10
        anchors.topMargin: 16
        anchors.bottomMargin: 8
        spacing: 6
    }
}
