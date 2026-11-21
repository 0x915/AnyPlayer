import QtQuick
import "../components"
import "../theme/MpcTheme.js" as Mpc

Item {
    id: root

    Rectangle {
        anchors.fill: parent
        color: Mpc.videoBg
    }

    Column {
        anchors.centerIn: parent
        spacing: 10

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "cpAnyPlayer"
            color: "#C8C8C8"
            font.pixelSize: 34
            font.bold: true
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("将文件拖放到此处，或使用“文件 → 打开文件”")
            color: "#8A8A8A"
            font.pixelSize: Mpc.fontPx
        }

        MpcButton {
            id: openButton
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("打开文件…")
            onClicked: app.requestOpenFile()
        }

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("后端：%1").arg(app.backendName)
            color: "#6E6E6E"
            font.pixelSize: Mpc.fontSmallPx
        }
    }

    DropArea {
        anchors.fill: parent
        onDropped: function (drop) {
            if (drop.hasUrls && drop.urls.length > 0)
                app.openUrl(drop.urls[0])
        }
    }

    Component.onCompleted: openButton.forceActiveFocus()
}
