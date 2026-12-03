import QtQuick
import Cpap 1.0

Item {
    NativeVideoItem {
        anchors.fill: parent
        source: app.videoSource
        // 设置面板打开时隐藏原生视频平面：Windows 子 HWND 始终在 QML 之上，
        // 否则会盖住停靠/全屏的选项页面。
        visible: app.player.hasMedia && !app.dialogOpen
    }
}
