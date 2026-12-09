import QtQuick
import QtQuick.Layouts
import "../../theme/MpcTheme.js" as Mpc

// 未实现功能的占位块：保留 MPC-HC 的界面位置并明确标记。
Rectangle {
    id: root

    property string text
    property string detail

    width: parent ? parent.width : 0
    implicitHeight: layout.implicitHeight + 20
    radius: app.ui.radius
    color: Mpc.lin("#181818")
    border.width: 1
    border.color: Mpc.lin("#3D3D3D")

    Column {
        id: layout
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 10
        spacing: 6

        Row {
            spacing: 8

            Rectangle {
                width: 58
                height: 18
                radius: app.ui.radius
                color: Mpc.lin("#4A3A10")
                border.width: 1
                border.color: Mpc.lin("#8A6D1F")

                Text {
                    anchors.centerIn: parent
                    text: qsTr("未实现")
                    color: Mpc.lin("#E8C46A")
                    font.pixelSize: 10
                }
            }

            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("占位界面")
                color: Mpc.textDim
                font.pixelSize: Mpc.fontSmallPx
            }
        }

        Text {
            width: layout.width
            text: root.text
            wrapMode: Text.WordWrap
            color: Mpc.textDim
            font.pixelSize: Mpc.fontSmallPx
        }

        Text {
            width: layout.width
            visible: root.detail.length > 0
            text: root.detail
            wrapMode: Text.WordWrap
            color: Mpc.lin("#7A7A7A")
            font.pixelSize: Mpc.fontSmallPx
        }
    }
}
