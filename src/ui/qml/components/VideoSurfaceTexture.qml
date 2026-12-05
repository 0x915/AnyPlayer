import QtQuick
import Cpap 1.0

// NativePipeline 视频层：由 C++ 的 VideoTextureItem 承载渲染结果，
// 浮层（进度条/控制栏/预览）都是普通 QML 项，天然叠在画面之上。
Item {
    id: root

    VideoTextureItem {
        objectName: "nativeVideoOutput"
        anchors.fill: parent
        visible: app.player.hasMedia && !app.dialogOpen

        // 帧信号来自工作线程，Qt 会自动排队到 GUI 线程。
        Component.onCompleted: {
            if (app.nativePipeline && typeof nativeVideo !== "undefined")
                nativeVideo.frameReady.connect(setFrame)
        }
    }
}
