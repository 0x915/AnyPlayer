import QtQuick
import Cpap 1.0

// NativePipeline 视频层：由 C++ 的 VideoTextureItem 承载渲染结果，
// 浮层（进度条/控制栏/预览）都是普通 QML 项，天然叠在画面之上。
Item {
    id: root

    // GPU 零拷贝（Windows/D3D11）：直接采样 libplacebo 渲染好的显存纹理。
    Loader {
        anchors.fill: parent
        active: app.gpuZeroCopy
        sourceComponent: Component {
            D3d11VideoItem {
                objectName: "nativeVideoOutput"
                visible: app.player.hasMedia && !app.dialogOpen
                Component.onCompleted: {
                    if (typeof nativeVideo !== "undefined")
                        nativeVideo.frameTextureReady.connect(setVideoTexture)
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
