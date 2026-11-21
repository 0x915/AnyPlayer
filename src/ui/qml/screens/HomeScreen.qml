import QtQuick
import QtQuick.Controls
import "../components"
import "../theme/Theme.js" as Theme

Item {
    id: root

    Rectangle {
        anchors.fill: parent
        color: Theme.bg
    }

    Column {
        anchors.centerIn: parent
        spacing: Theme.spacingL

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "cpAnyPlayer"
            color: Theme.text
            font.pixelSize: 40
            font.weight: Font.Bold
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("同一套交互，三个平台")
            color: Theme.textDim
            font.pixelSize: Theme.fontM
        }

        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: Theme.spacingM

            CpapButton {
                id: openFileButton
                text: qsTr("打开文件")
                primary: true
                onClicked: app.requestOpenFile()
            }
            CpapButton {
                text: qsTr("打开地址")
                onClicked: app.requestOpenUrl()
            }
            CpapButton {
                text: qsTr("设置")
                onClicked: app.requestScreen("settings")
            }
            CpapButton {
                text: qsTr("关于")
                onClicked: app.requestScreen("about")
            }
        }

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("后端：%1 · 输入：键盘%2%3%4")
                      .arg(app.backendName)
                      .arg(app.hasPointer ? qsTr(" / 鼠标") : "")
                      .arg(app.hasTouch ? qsTr(" / 触摸") : "")
                      .arg(app.hasGamepad ? qsTr(" / 手柄") : "")
            color: Theme.textDim
            font.pixelSize: Theme.fontS
        }
    }

    Component.onCompleted: openFileButton.forceActiveFocus()
}
