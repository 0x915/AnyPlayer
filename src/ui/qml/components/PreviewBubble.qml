// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import "../theme/MpcTheme.js" as Mpc

// 进度条帧预览气泡（场景内叠加项）。
Rectangle {
    id: bubble

    /// 底部叠加的时间/章节文字
    property string labelText: ""
    /// 右下角的帧信息（帧率 / 当前秒内帧位 / 全局帧号）
    property string infoText: ""
    property real thumbHeight: 160
    /// 预览帧的实际宽高比（由 Image 回填）。固定 16:9 会让 4:3 / 2.35:1 的片子
    /// 在气泡左右留出黑边——气泡宽度必须跟着画面走。
    property real frameAspect: 16 / 9
    /// 气泡的物理像素高度（= 缩略图解码的目标高度），用于让 Qt 1:1 贴图不发虚。
    property int pixelHeight: 0

    readonly property real thumbWidth: Math.max(1, Math.round(thumbHeight * frameAspect))
    readonly property bool hasFrame: app.player.previewSupported
                                     && app.player.previewRevision > 0

    width: thumbWidth
    height: Math.round(thumbHeight)
    // 直角矩形框（不用圆角，与 MPC-HC 的预览窗一致）
    radius: app.ui.radius
    color: Mpc.lin("#E6000000")
    clip: true

    Image {
        id: previewImage

        anchors.fill: parent
        visible: bubble.hasFrame && status === Image.Ready
        source: bubble.hasFrame
                ? "image://preview/thumb?" + app.player.previewRevision
                : ""
        // 与解码侧的目标高度一致（物理像素）：既不放大也不缩小，画面最锐利。
        sourceSize.height: bubble.pixelHeight > 0
                           ? bubble.pixelHeight
                           : Math.round(bubble.thumbHeight * 2)
        fillMode: Image.PreserveAspectFit
        cache: false
        asynchronous: true

        onStatusChanged: {
            if (status === Image.Ready && implicitHeight > 0)
                bubble.frameAspect = implicitWidth / implicitHeight
        }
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
        color: Mpc.lin("#99000000")

        Text {
            id: labelLeft
            anchors.left: parent.left
            anchors.leftMargin: 5
            anchors.right: infoRight.left
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            text: bubble.labelText
            color: Mpc.text
            font.pixelSize: 11
            elide: Text.ElideRight
        }

        Text {
            id: infoRight
            anchors.right: parent.right
            anchors.rightMargin: 5
            anchors.verticalCenter: parent.verticalCenter
            text: bubble.infoText
            color: Mpc.textDim
            font.pixelSize: 11
        }
    }

    // 边框必须是覆盖层：Image 用 anchors.fill 会盖住 Rectangle 自带的 border。
    Rectangle {
        anchors.fill: parent
        color: "transparent"
        radius: app.ui.radius
        border.width: 1
        border.color: Mpc.lin("#B4B4B4")
        z: 100
    }
}
