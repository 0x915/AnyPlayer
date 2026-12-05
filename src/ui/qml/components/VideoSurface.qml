import QtQuick

// 视频层槽位（doc/17 §6.3）：NativePipeline 是唯一后端，
// 视频渲染进 Qt 场景纹理，浮层（进度条/控制栏/预览）都是普通 QML 项叠在上面。
Item {
    id: root

    Loader {
        anchors.fill: parent
        active: app.videoAvailable
        source: Qt.resolvedUrl("VideoSurfaceTexture.qml")
    }
}
