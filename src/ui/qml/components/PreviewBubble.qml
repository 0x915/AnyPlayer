// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import "../theme/MpcTheme.js" as Mpc

// 进度条帧预览气泡（内容与载体解耦）。
//
// 载体有两种，视觉结果必须一致：
//   · 独立穿透置顶窗（Windows / Linux 桌面）：可浮在原生视频画面之上
//   · 场景内 Item（Android 内嵌 UI）：直接叠在 QML 层
Rectangle {
    id: bubble

    /// 底部叠加的时间/章节文字
    property string labelText: ""
    property real thumbHeight: 160
    readonly property real thumbWidth: Math.round(thumbHeight * 16 / 9)

    readonly property bool hasFrame: app.player.previewSupported
                                     && app.player.previewRevision > 0

    width: thumbWidth
    height: Math.round(thumbHeight)
    radius: 4
    color: "#E6000000"
    border.width: 1
    border.color: "#4A4A4A"
    clip: true

    Image {
        id: previewImage

        anchors.fill: parent
        visible: bubble.hasFrame && status === Image.Ready
        source: bubble.hasFrame
                ? "image://preview/thumb?" + app.player.previewRevision
                : ""
        sourceSize.height: Math.round(bubble.thumbHeight * 2)
        fillMode: Image.PreserveAspectFit
        cache: false
        asynchronous: true
    }

    // 无帧时的占位（例如缩略图解码器不可用）
    Text {
        anchors.centerIn: parent
        visible: !previewImage.visible
        text: app.player.previewSupported ? qsTr("…") : qsTr("预览不可用")
        color: Mpc.textDim
        font.pixelSize: 11
    }

    Rectangle {
        visible: previewImage.visible
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: Math.min(18, Math.round(bubble.height / 6))
        color: "#99000000"

        Text {
            anchors.fill: parent
            anchors.leftMargin: 5
            anchors.rightMargin: 5
            verticalAlignment: Text.AlignVCenter
            text: bubble.labelText
            color: Mpc.text
            font.pixelSize: 11
            elide: Text.ElideRight
        }
    }
}
