import QtQuick
import Cpap 1.0

// NativePipeline 视频层：由 C++ 的 D3d11VideoItem / VideoTextureItem 承载渲染结果。
//
// 关键点：这一层只覆盖「视频实际显示的区域」（保持宽高比后的矩形），
// 渲染目标就是它的物理像素尺寸 —— 于是
//   · libplacebo 在显示分辨率上做缩放（配置的 lanczos/ewa 才真正生效）
//   · libass 也在显示分辨率上渲染，字幕不需要任何二次缩放，像素级清晰
//   · Qt 只是把纹理 1:1 贴上去，不再参与缩放
// 浮层（进度条/控制栏/预览）是普通 QML 项，天然叠在画面之上。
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
        const dpr = window.screen ? window.screen.devicePixelRatio : 1
        app.updateNativeSurfaceSize(Math.round(layerWidth * dpr), Math.round(layerHeight * dpr))
    }

    onLayerWidthChanged: reportSurfaceSize()
    onLayerHeightChanged: reportSurfaceSize()
    Component.onCompleted: reportSurfaceSize()

    // GPU 零拷贝（Windows/D3D11）：Qt 创建纹理，我们直接渲染进去。
    Loader {
        id: zeroCopyLayer
        width: root.layerWidth
        height: root.layerHeight
        anchors.centerIn: parent
        active: app.gpuZeroCopy
        sourceComponent: Component {
            D3d11VideoItem {
                objectName: "nativeVideoOutput"
                visible: app.player.hasMedia && !app.dialogOpen
                renderScale: app.renderScale()
                Component.onCompleted: {
                    if (typeof nativeVideo === "undefined")
                        return
                    nativeVideo.videoFormatKnown.connect(onVideoFormat)
                    nativeVideo.framePresented.connect(markFrameReady)
                    nativeVideo.requestRepaint.connect(markFrameReady)
                    textureAttached.connect(nativeVideo.attachPresentTarget)
                    setPlayer(nativeVideo)
                    // 信号可能在项创建之前就发过了，这里主动取一次。
                    if (nativeVideo.videoWidth() > 0) {
                        root.updateVideoFormat(nativeVideo.videoWidth(), nativeVideo.videoHeight())
                        setVideoFormat(nativeVideo.videoWidth(), nativeVideo.videoHeight(),
                                       nativeVideo.videoHdr())
                    }
                }

                function onVideoFormat(w, h, hdr) {
                    root.updateVideoFormat(w, h)
                    setVideoFormat(w, h, hdr)
                }
            }
        }
    }

    // 回读路径（其他平台 / 无 D3D11 共享时）。
    Loader {
        id: readbackLayer
        width: root.layerWidth
        height: root.layerHeight
        anchors.centerIn: parent
        active: !app.gpuZeroCopy
        sourceComponent: Component {
            VideoTextureItem {
                objectName: "nativeVideoOutput"
                visible: app.player.hasMedia && !app.dialogOpen
                Component.onCompleted: {
                    if (app.nativePipeline && typeof nativeVideo !== "undefined") {
                        nativeVideo.videoFormatKnown.connect(function (w, h) {
                            root.updateVideoFormat(w, h)
                        })
                        nativeVideo.frameReady.connect(setFrame)
                        if (nativeVideo.videoWidth() > 0)
                            root.updateVideoFormat(nativeVideo.videoWidth(),
                                                   nativeVideo.videoHeight())
                    }
                }
            }
        }
    }
}
