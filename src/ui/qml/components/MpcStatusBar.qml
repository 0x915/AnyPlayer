import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../theme/MpcTheme.js" as Mpc

// MPC-HC 风格状态栏
Rectangle {
    id: root

    color: Mpc.statusBg
    implicitHeight: 22

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: 1
        color: Mpc.border
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 6
        anchors.rightMargin: 6
        spacing: 8

        Text {
            Layout.fillWidth: true
            text: app.player.hasMedia
                  ? qsTr("正在播放：%1").arg(app.player.title)
                  : qsTr("就绪")
            color: Mpc.text
            font.pixelSize: Mpc.fontSmallPx
            elide: Text.ElideRight
        }

        Rectangle { width: 1; height: 14; color: Mpc.border; visible: app.player.hasMedia }
        Text {
            text: app.player.stateText
            color: Mpc.textDim
            font.pixelSize: Mpc.fontSmallPx
            visible: app.player.hasMedia
        }

        Rectangle { width: 1; height: 14; color: Mpc.border }
        Text {
            text: app.player.videoInfo.length > 0 ? app.player.videoInfo : qsTr("—")
            color: Mpc.textDim
            font.pixelSize: Mpc.fontSmallPx
        }

        Rectangle { width: 1; height: 14; color: Mpc.border }
        Text {
            text: app.player.hwdecActive ? qsTr("硬解") : qsTr("软解")
            color: Mpc.textDim
            font.pixelSize: Mpc.fontSmallPx
        }

        Rectangle { width: 1; height: 14; color: Mpc.border }
        Text {
            text: app.player.outputHdr
            color: Mpc.textDim
            font.pixelSize: Mpc.fontSmallPx
        }
    }
}
