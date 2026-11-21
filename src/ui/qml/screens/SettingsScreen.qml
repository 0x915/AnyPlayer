import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"
import "../theme/Theme.js" as Theme

Item {
    id: root

    Rectangle {
        anchors.fill: parent
        color: Theme.bg
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.spacingL
        spacing: Theme.spacingM

        RowLayout {
            Layout.fillWidth: true
            Text {
                text: qsTr("设置")
                color: Theme.text
                font.pixelSize: Theme.fontXL
                font.weight: Font.DemiBold
            }
            Item { Layout.fillWidth: true }
            CpapButton {
                text: qsTr("返回")
                onClicked: app.back()
            }
        }

        Text {
            text: qsTr("效果面（只读）")
            color: Theme.textDim
            font.pixelSize: Theme.fontS
        }

        GridLayout {
            columns: 2
            columnSpacing: Theme.spacingL
            rowSpacing: Theme.spacingS

            Text { text: qsTr("渲染后端"); color: Theme.textDim; font.pixelSize: Theme.fontM }
            Text { text: app.backendName; color: Theme.text; font.pixelSize: Theme.fontM }

            Text { text: qsTr("硬件解码"); color: Theme.textDim; font.pixelSize: Theme.fontM }
            Text { text: app.player.hwdecActive ? qsTr("开启") : qsTr("关闭"); color: Theme.text; font.pixelSize: Theme.fontM }

            Text { text: qsTr("输出 HDR"); color: Theme.textDim; font.pixelSize: Theme.fontM }
            Text { text: app.player.outputHdr; color: Theme.text; font.pixelSize: Theme.fontM }

            Text { text: qsTr("源 HDR"); color: Theme.textDim; font.pixelSize: Theme.fontM }
            Text { text: app.player.sourceHdr; color: Theme.text; font.pixelSize: Theme.fontM }

            Text { text: qsTr("视频"); color: Theme.textDim; font.pixelSize: Theme.fontM }
            Text {
                text: app.player.videoInfo.length > 0 ? app.player.videoInfo : qsTr("—")
                color: Theme.text
                font.pixelSize: Theme.fontM
            }

            Text { text: qsTr("音频"); color: Theme.textDim; font.pixelSize: Theme.fontM }
            Text {
                text: app.player.audioInfo.length > 0 ? app.player.audioInfo : qsTr("—")
                color: Theme.text
                font.pixelSize: Theme.fontM
            }
        }

        Rectangle {
            Layout.fillWidth: true
            height: 1
            color: "#2E323A"
        }

        Text {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: qsTr("HDR 直通属于效果面，按平台独立实现（v1.0）。v0.1 统一使用 SDR 渲染路径，并对 HDR 源做 tone mapping。")
            color: Theme.textDim
            font.pixelSize: Theme.fontS
        }

        Item { Layout.fillHeight: true }
    }

    Component.onCompleted: {
        // 让返回按钮获得焦点，键盘/手柄可直接返回
    }
}
