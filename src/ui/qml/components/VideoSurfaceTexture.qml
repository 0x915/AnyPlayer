import QtQuick
import Cpap 1.0

// NativePipeline 视频层：由 C++ 的 VideoTextureItem 承载渲染结果，
// 浮层（进度条/控制栏/预览）都是普通 QML 项，天然叠在画面之上。
Item {
    id: root

    // GPU 零拷贝（Windows/D3D11）：Qt 创建纹理，我们直接渲染进去。
    Loader {
        anchors.fill: parent
        active: app.gpuZeroCopy
        sourceComponent: Component {
            D3d11VideoItem {
                objectName: "nativeVideoOutput"
                visible: app.player.hasMedia && !app.dialogOpen
                Component.onCompleted: {
                    if (typeof nativeVideo === "undefined")
                        return
                    nativeVideo.videoFormatKnown.connect(setVideoFormat)
                    nativeVideo.framePresented.connect(markFrameReady)
                    nativeVideo.requestRepaint.connect(markFrameReady)
                    textureAttached.connect(nativeVideo.attachPresentTarget)
                    setPlayer(nativeVideo)
                    // 信号可能在项创建之前就发过了，这里主动取一次。
                    if (nativeVideo.videoWidth() > 0)
                        setVideoFormat(nativeVideo.videoWidth(), nativeVideo.videoHeight(),
                                       nativeVideo.videoHdr())
                }
            }
        }
    }

    // 回读路径（其他平台 / 无 D3D11 共享时）。
    Loader {
        anchors.fill: parent
        active: !app.gpuZeroCopy
        sourceComponent: Component {
            VideoTextureItem {
                objectName: "nativeVideoOutput"
                visible: app.player.hasMedia && !app.dialogOpen
                Component.onCompleted: {
                    if (app.nativePipeline && typeof nativeVideo !== "undefined")
                        nativeVideo.frameReady.connect(setFrame)
                }
            }
        }
    }
}



