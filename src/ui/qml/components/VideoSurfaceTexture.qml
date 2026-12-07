import QtQuick
import QtQuick.Window
import Cpap 1.0

// NativePipeline 视频层：由平台提供的 `VideoOutputItem` 承载渲染结果。
//
// 关键点：这一层只覆盖「视频实际显示的区域」（保持宽高比后的矩形），
// 渲染目标就是它的物理像素尺寸 —— 于是
//   · libplacebo 在显示分辨率上做缩放（配置的 lanczos/ewa 才真正生效）
//   · libass 也在显示分辨率上渲染，字幕不需要任何二次缩放，像素级清晰
//   · Qt 只是把纹理 1:1 贴上去，不再参与缩放
// 浮层（进度条/控制栏/预览）是普通 QML 项，天然叠在画面之上。
//
// 零拷贝 / 回读由平台实现决定（`VideoOutputItem` 内部处理）：
// QML 里不出现任何平台专有类型名或平台判断。
Item {
    id: root

    property int videoPixelWidth: 0
    property int videoPixelHeight: 0

    readonly property real videoAspect: (videoPixelWidth > 0 && videoPixelHeight > 0)
                                        ? videoPixelWidth / videoPixelHeight : 16.0 / 9.0
    readonly property real areaAspect: height > 0 ? width / height : 16.0 / 9.0
    readonly property real layerWidth: videoAspect > areaAspect ? width : height * videoAspect
    readonly property real layerHeight: videoAspect > areaAspect ? width / videoAspect : height

    function updateVideoFormat(w, h) {
        if (w > 0 && h > 0) {
            videoPixelWidth = w
            videoPixelHeight = h
        }
    }

    function reportSurfaceSize() {
        if (layerWidth < 1 || layerHeight < 1)
            return
        // 拖动窗口边缘期间每帧重建渲染目标会明显掉帧：拖动中沿用原尺寸（纹理临时缩放），
        // 松手后再按最终尺寸重建一次（见下面 resizing 的 Connections）。
        const win = Window.window
        if (win && win.resizing)
            return
        const dpr = window.screen ? window.screen.devicePixelRatio : 1
        app.updateVideoSurfaceSize(Math.round(layerWidth * dpr), Math.round(layerHeight * dpr))
    }

    Connections {
        target: Window.window
        function onResizingChanged() {
            const win = Window.window
            if (win && !win.resizing)
                root.reportSurfaceSize()
        }
    }

    onLayerWidthChanged: reportSurfaceSize()
    onLayerHeightChanged: reportSurfaceSize()
    Component.onCompleted: reportSurfaceSize()

    VideoOutputItem {
        objectName: "nativeVideoOutput"
        width: root.layerWidth
        height: root.layerHeight
        anchors.centerIn: parent
        visible: app.player.hasMedia && !app.dialogOpen
        renderScale: app.renderScale()
        zeroCopy: app.gpuZeroCopy

        onVideoFormatChanged: function (w, h) {
            root.updateVideoFormat(w, h)
        }

        Component.onCompleted: {
            if (typeof nativeVideo !== "undefined")
                attachPlayer(nativeVideo)
        }
    }
}
