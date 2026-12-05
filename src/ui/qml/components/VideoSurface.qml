import QtQuick

// 唯一按「后端能力」选择视频实现的槽位（doc/17 §6.3）。
// 几何恒定，能力差异只影响浮层载体，不影响布局与交互。
Item {
    id: root

    Loader {
        anchors.fill: parent
        active: app.videoAvailable
        source: app.nativePipeline
                ? Qt.resolvedUrl("VideoSurfaceTexture.qml")
                : (app.player.videoNativeSurface
                   ? Qt.resolvedUrl("VideoSurfaceNative.qml")
                   : Qt.resolvedUrl("VideoSurfaceFbo.qml"))
    }
}
