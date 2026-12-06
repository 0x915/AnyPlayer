import QtQuick
import "../theme/MpcTheme.js" as Mpc

// 深色分组框
Rectangle {
    id: root

    property string title
    default property alias content: inner.data

    color: "transparent"
    border.width: 1
    border.color: Mpc.border
    radius: app.ui.radius
    implicitHeight: inner.implicitHeight + 30

    Rectangle {
        id: labelBackground
        x: 10
        y: -8
        width: label.width + 8
        height: label.height
        color: Mpc.face

        Text {
            id: label
            anchors.centerIn: parent
            text: root.title
            color: Mpc.textDim
            font.pixelSize: Mpc.fontPx
        }
    }

    Column {
        id: inner
        anchors.fill: parent
        anchors.leftMargin: 12
        anchors.rightMargin: 12
        anchors.topMargin: 18
        anchors.bottomMargin: 10
        spacing: 8
    }
}
