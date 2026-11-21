import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"
import "../theme/MpcTheme.js" as Mpc

// 现代 MPC-HC 风格选项窗口
Window {
    id: dialog

    property bool dirty: false
    property int initialCategory: 0

    width: 760
    height: 560
    minimumWidth: 680
    minimumHeight: 460
    color: Mpc.face
    title: qsTr("选项")
    flags: Qt.Dialog
    modality: Qt.ApplicationModal
    visible: false

    readonly property var scaleValues: ["ewa_lanczossharp", "spline36", "bicubic", "nearest"]
    readonly property var scaleNames: ["EWA Lanczos Sharp", "Spline36", "Bicubic", "Nearest"]
    readonly property var dscaleValues: ["hermite", "catmull_rom", "mitchell", "lanczos", "spline36"]
    readonly property var dscaleNames: ["Hermite", "Catmull-Rom", "Mitchell", "Lanczos", "Spline36"]
    readonly property var cscaleValues: ["bilinear", "bicubic", "spline36", "ewa_lanczos"]
    readonly property var cscaleNames: ["Bilinear", "Bicubic", "Spline36", "EWA Lanczos"]
    readonly property var toneValues: ["bt.2390", "spline", "mobius", "clip"]
    readonly property var toneNames: ["BT.2390", "Spline", "Mobius", "Clip"]
    readonly property var ditherValues: ["fruit", "ordered", "no"]
    readonly property var ditherNames: [qsTr("Fruit"), qsTr("Ordered"), qsTr("关闭")]

    onVisibleChanged: {
        if (visible) {
            loadDraft()
            categoryList.currentIndex = Math.max(0, Math.min(initialCategory, categoryList.count - 1))
            categoryList.forceActiveFocus()
        }
    }

    Shortcut {
        sequences: ["Esc"]
        context: Qt.WindowShortcut
        onActivated: dialog.close()
    }

    QtObject {
        id: draft
        property bool rememberPosition: true
        property int defaultVolume: 100
        property bool mutedOnStart: false
        property bool subtitleVisible: true
        property int subtitleFontSize: 55
        property int autohideMs: 3000

        property string scale: "ewa_lanczossharp"
        property string dscale: "hermite"
        property string cscale: "bilinear"
        property string toneMapping: "bt.2390"
        property string dither: "fruit"
        property real antiring: 0.6
        property real sharpen: 0.2
        property real gamma: 0
        property real contrast: 0
        property real brightness: 0
        property real saturation: 0
        property bool deband: true
        property bool interpolation: false
        property bool deinterlace: true
        property bool sigmoidUpscaling: true
        property bool correctDownscaling: true
        property bool linearDownscaling: true
    }

    function loadDraft() {
        draft.rememberPosition = app.settings.get("playback/rememberPosition", true)
        draft.defaultVolume = Math.round(app.settings.get("audio/volume", 100))
        draft.mutedOnStart = app.settings.get("audio/muted", false)
        draft.subtitleVisible = app.settings.get("subtitles/visible", true)
        draft.subtitleFontSize = app.settings.get("subtitles/fontSize", 55)
        draft.autohideMs = app.autohideMs

        draft.scale = app.settings.get("video/scale", "ewa_lanczossharp")
        draft.dscale = app.settings.get("video/dscale", "hermite")
        draft.cscale = app.settings.get("video/cscale", "bilinear")
        draft.toneMapping = app.settings.get("video/toneMapping", "bt.2390")
        draft.dither = app.settings.get("video/dither", "fruit")
        draft.antiring = app.settings.get("video/antiring", 0.6)
        draft.sharpen = app.settings.get("video/sharpen", 0.2)
        draft.gamma = app.settings.get("video/gamma", 0)
        draft.contrast = app.settings.get("video/contrast", 0)
        draft.brightness = app.settings.get("video/brightness", 0)
        draft.saturation = app.settings.get("video/saturation", 0)
        draft.deband = app.settings.get("video/deband", true)
        draft.interpolation = app.settings.get("video/interpolation", false)
        draft.deinterlace = app.settings.get("video/deinterlace", true)
        draft.sigmoidUpscaling = app.settings.get("video/sigmoidUpscaling", true)
        draft.correctDownscaling = app.settings.get("video/correctDownscaling", true)
        draft.linearDownscaling = app.settings.get("video/linearDownscaling", true)

        cbRemember.checked = draft.rememberPosition
        cbMuted.checked = draft.mutedOnStart
        cbSubVisible.checked = draft.subtitleVisible
        slVolume.value = draft.defaultVolume
        slSubSize.value = draft.subtitleFontSize
        slAutohide.value = draft.autohideMs

        comboScale.currentIndex = Math.max(0, scaleValues.indexOf(draft.scale))
        comboDscale.currentIndex = Math.max(0, dscaleValues.indexOf(draft.dscale))
        comboCscale.currentIndex = Math.max(0, cscaleValues.indexOf(draft.cscale))
        comboTone.currentIndex = Math.max(0, toneValues.indexOf(draft.toneMapping))
        comboDither.currentIndex = Math.max(0, ditherValues.indexOf(draft.dither))
        slSharpen.value = draft.sharpen
        slAntiring.value = draft.antiring
        slGamma.value = draft.gamma
        slContrast.value = draft.contrast
        slBrightness.value = draft.brightness
        slSaturation.value = draft.saturation
        cbDeband.checked = draft.deband
        cbInterp.checked = draft.interpolation
        cbDeinterlace.checked = draft.deinterlace
        cbSigmoid.checked = draft.sigmoidUpscaling
        cbCorrectDown.checked = draft.correctDownscaling
        cbLinearDown.checked = draft.linearDownscaling

        dirty = false
    }

    function applyDraft() {
        app.settings.set("playback/rememberPosition", draft.rememberPosition)
        app.settings.set("audio/volume", draft.defaultVolume)
        app.player.setVolume(draft.defaultVolume)
        app.settings.set("audio/muted", draft.mutedOnStart)
        app.player.setMuted(draft.mutedOnStart)
        app.setAutohideMs(draft.autohideMs)
        app.applySubtitleStyle(draft.subtitleFontSize, draft.subtitleVisible)

        app.settings.set("video/scale", draft.scale)
        app.settings.set("video/dscale", draft.dscale)
        app.settings.set("video/cscale", draft.cscale)
        app.settings.set("video/toneMapping", draft.toneMapping)
        app.settings.set("video/dither", draft.dither)
        app.settings.set("video/antiring", draft.antiring)
        app.settings.set("video/sharpen", draft.sharpen)
        app.settings.set("video/gamma", draft.gamma)
        app.settings.set("video/contrast", draft.contrast)
        app.settings.set("video/brightness", draft.brightness)
        app.settings.set("video/saturation", draft.saturation)
        app.settings.set("video/deband", draft.deband)
        app.settings.set("video/interpolation", draft.interpolation)
        app.settings.set("video/deinterlace", draft.deinterlace)
        app.settings.set("video/sigmoidUpscaling", draft.sigmoidUpscaling)
        app.settings.set("video/correctDownscaling", draft.correctDownscaling)
        app.settings.set("video/linearDownscaling", draft.linearDownscaling)
        app.settings.sync()

        app.applyVideoSettings()
        dirty = false
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 10

            // 左侧分类
            Rectangle {
                Layout.preferredWidth: 168
                Layout.fillHeight: true
                color: "#171717"
                radius: 6
                border.width: 1
                border.color: Mpc.border

                ListView {
                    id: categoryList
                    anchors.fill: parent
                    anchors.margins: 4
                    focus: true
                    clip: true
                    model: [qsTr("播放器"), qsTr("画面"), qsTr("音频"),
                            qsTr("字幕"), qsTr("界面"), qsTr("快捷键"), qsTr("关于")]
                    currentIndex: 0
                    boundsBehavior: Flickable.StopAtBounds

                    delegate: Rectangle {
                        width: categoryList.width
                        height: app.hasTouch ? 38 : 30
                        radius: 4
                        color: ListView.isCurrentItem ? Mpc.highlight : "transparent"

                        Text {
                            anchors.left: parent.left
                            anchors.leftMargin: 10
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData
                            color: ListView.isCurrentItem ? Mpc.highlightText : Mpc.text
                            font.pixelSize: Mpc.fontPx
                        }

                        MouseArea {
                            anchors.fill: parent
                            onClicked: categoryList.currentIndex = index
                        }
                    }
                }
            }

            // 右侧页面
            StackLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: categoryList.currentIndex

                // ---------- 播放器 ----------
                Item {
                    Column {
                        anchors.fill: parent
                        spacing: 14

                        MpcGroupBox {
                            width: parent.width
                            title: qsTr("播放")
                            MpcCheckBox {
                                id: cbRemember
                                text: qsTr("记住每个文件的播放位置")
                                onToggled: {
                                    draft.rememberPosition = checked
                                    dialog.dirty = true
                                }
                            }
                            Text {
                                width: parent.width
                                wrapMode: Text.WordWrap
                                text: qsTr("下次打开同一文件时从上次位置继续。接近结尾的位置不会被记住。")
                                color: Mpc.textDim
                                font.pixelSize: Mpc.fontSmallPx
                            }
                        }

                        MpcGroupBox {
                            width: parent.width
                            title: qsTr("提示")
                            Text {
                                width: parent.width
                                wrapMode: Text.WordWrap
                                text: qsTr("画面缩放、锐化、去色带、色调映射等选项位于“画面”页。")
                                color: Mpc.textDim
                                font.pixelSize: Mpc.fontSmallPx
                            }
                        }

                        Item { width: 1; height: 1 }
                    }
                }

                // ---------- 画面 ----------
                Item {
                    ScrollView {
                        id: videoScroll
                        anchors.fill: parent
                        clip: true
                        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

                        Column {
                            width: videoScroll.availableWidth - 4
                            spacing: 14

                            MpcGroupBox {
                                width: parent.width
                                title: qsTr("渲染 / HDR")
                                Grid {
                                    columns: 2
                                    columnSpacing: 24
                                    rowSpacing: 6
                                    Text { text: qsTr("渲染后端"); color: Mpc.textDim; font.pixelSize: Mpc.fontPx }
                                    Text { text: app.backendName; color: Mpc.text; font.pixelSize: Mpc.fontPx }
                                    Text { text: qsTr("输出路径"); color: Mpc.textDim; font.pixelSize: Mpc.fontPx }
                                    Text {
                                        text: app.nativeVideo ? qsTr("原生窗口（D3D11，支持 HDR 直通）") : qsTr("Qt FBO（SDR）")
                                        color: Mpc.text
                                        font.pixelSize: Mpc.fontPx
                                    }
                                    Text { text: qsTr("硬件解码"); color: Mpc.textDim; font.pixelSize: Mpc.fontPx }
                                    Text {
                                        text: app.player.hwdecActive ? qsTr("开启") : qsTr("关闭")
                                        color: Mpc.text
                                        font.pixelSize: Mpc.fontPx
                                    }
                                    Text { text: qsTr("输出色彩"); color: Mpc.textDim; font.pixelSize: Mpc.fontPx }
                                    Text { text: app.player.outputHdr; color: Mpc.text; font.pixelSize: Mpc.fontPx }
                                    Text { text: qsTr("源 HDR"); color: Mpc.textDim; font.pixelSize: Mpc.fontPx }
                                    Text { text: app.player.sourceHdr; color: Mpc.text; font.pixelSize: Mpc.fontPx }
                                }
                                Text {
                                    width: parent.width
                                    wrapMode: Text.WordWrap
                                    text: qsTr("HDR 直通由 mpv gpu-next 的 D3D11 交换链完成；需要显示器开启 HDR。SDR 显示时自动 tone mapping。")
                                    color: Mpc.textDim
                                    font.pixelSize: Mpc.fontSmallPx
                                }
                            }

                            MpcGroupBox {
                                width: parent.width
                                title: qsTr("缩放")
                                Row {
                                    width: parent.width
                                    spacing: 8
                                    Text { text: qsTr("上采样"); color: Mpc.text; font.pixelSize: Mpc.fontPx; width: 84; anchors.verticalCenter: parent.verticalCenter }
                                    MpcComboBox {
                                        id: comboScale
                                        width: parent.width - 100
                                        model: dialog.scaleNames
                                        onActivated: {
                                            draft.scale = dialog.scaleValues[index]
                                            dialog.dirty = true
                                        }
                                    }
                                }
                                Row {
                                    width: parent.width
                                    spacing: 8
                                    Text { text: qsTr("下采样"); color: Mpc.text; font.pixelSize: Mpc.fontPx; width: 84; anchors.verticalCenter: parent.verticalCenter }
                                    MpcComboBox {
                                        id: comboDscale
                                        width: parent.width - 100
                                        model: dialog.dscaleNames
                                        onActivated: {
                                            draft.dscale = dialog.dscaleValues[index]
                                            dialog.dirty = true
                                        }
                                    }
                                }
                                Row {
                                    width: parent.width
                                    spacing: 8
                                    Text { text: qsTr("色度上采样"); color: Mpc.text; font.pixelSize: Mpc.fontPx; width: 84; anchors.verticalCenter: parent.verticalCenter }
                                    MpcComboBox {
                                        id: comboCscale
                                        width: parent.width - 100
                                        model: dialog.cscaleNames
                                        onActivated: {
                                            draft.cscale = dialog.cscaleValues[index]
                                            dialog.dirty = true
                                        }
                                    }
                                }
                                MpcCheckBox {
                                    id: cbCorrectDown
                                    text: qsTr("线性光下采样（correct-downscaling）")
                                    onToggled: { draft.correctDownscaling = checked; dialog.dirty = true }
                                }
                                MpcCheckBox {
                                    id: cbLinearDown
                                    text: qsTr("linear-downscaling")
                                    onToggled: { draft.linearDownscaling = checked; dialog.dirty = true }
                                }
                                MpcCheckBox {
                                    id: cbSigmoid
                                    text: qsTr("S 曲线上采样（sigmoid-upscaling）")
                                    onToggled: { draft.sigmoidUpscaling = checked; dialog.dirty = true }
                                }
                            }

                            MpcGroupBox {
                                width: parent.width
                                title: qsTr("增强")
                                Row {
                                    width: parent.width
                                    spacing: 8
                                    Text { text: qsTr("锐化"); color: Mpc.text; font.pixelSize: Mpc.fontPx; width: 84; anchors.verticalCenter: parent.verticalCenter }
                                    MpcSlider {
                                        id: slSharpen
                                        width: parent.width - 156
                                        from: 0
                                        to: 1.5
                                        stepSize: 0.05
                                        onMoved: { draft.sharpen = value; dialog.dirty = true }
                                    }
                                    Text {
                                        text: draft.sharpen.toFixed(2)
                                        color: Mpc.textDim
                                        font.pixelSize: Mpc.fontSmallPx
                                        width: 44
                                        anchors.verticalCenter: parent.verticalCenter
                                    }
                                }
                                Row {
                                    width: parent.width
                                    spacing: 8
                                    Text { text: qsTr("抗振铃"); color: Mpc.text; font.pixelSize: Mpc.fontPx; width: 84; anchors.verticalCenter: parent.verticalCenter }
                                    MpcSlider {
                                        id: slAntiring
                                        width: parent.width - 156
                                        from: 0
                                        to: 1
                                        stepSize: 0.05
                                        onMoved: { draft.antiring = value; dialog.dirty = true }
                                    }
                                    Text {
                                        text: draft.antiring.toFixed(2)
                                        color: Mpc.textDim
                                        font.pixelSize: Mpc.fontSmallPx
                                        width: 44
                                        anchors.verticalCenter: parent.verticalCenter
                                    }
                                }
                                MpcCheckBox {
                                    id: cbDeband
                                    text: qsTr("去色带（deband）")
                                    onToggled: { draft.deband = checked; dialog.dirty = true }
                                }
                                MpcCheckBox {
                                    id: cbInterp
                                    text: qsTr("插帧（interpolation）")
                                    onToggled: { draft.interpolation = checked; dialog.dirty = true }
                                }
                                MpcCheckBox {
                                    id: cbDeinterlace
                                    text: qsTr("自动去隔行（deinterlace）")
                                    onToggled: { draft.deinterlace = checked; dialog.dirty = true }
                                }
                            }

                            MpcGroupBox {
                                width: parent.width
                                title: qsTr("色彩")
                                Row {
                                    width: parent.width
                                    spacing: 8
                                    Text { text: qsTr("伽马"); color: Mpc.text; font.pixelSize: Mpc.fontPx; width: 84; anchors.verticalCenter: parent.verticalCenter }
                                    MpcSlider {
                                        id: slGamma
                                        width: parent.width - 156
                                        from: -100
                                        to: 100
                                        stepSize: 1
                                        onMoved: { draft.gamma = Math.round(value); dialog.dirty = true }
                                    }
                                    Text {
                                        text: draft.gamma
                                        color: Mpc.textDim
                                        font.pixelSize: Mpc.fontSmallPx
                                        width: 44
                                        anchors.verticalCenter: parent.verticalCenter
                                    }
                                }
                                Row {
                                    width: parent.width
                                    spacing: 8
                                    Text { text: qsTr("对比度"); color: Mpc.text; font.pixelSize: Mpc.fontPx; width: 84; anchors.verticalCenter: parent.verticalCenter }
                                    MpcSlider {
                                        id: slContrast
                                        width: parent.width - 156
                                        from: -100
                                        to: 100
                                        stepSize: 1
                                        onMoved: { draft.contrast = Math.round(value); dialog.dirty = true }
                                    }
                                    Text {
                                        text: draft.contrast
                                        color: Mpc.textDim
                                        font.pixelSize: Mpc.fontSmallPx
                                        width: 44
                                        anchors.verticalCenter: parent.verticalCenter
                                    }
                                }
                                Row {
                                    width: parent.width
                                    spacing: 8
                                    Text { text: qsTr("亮度"); color: Mpc.text; font.pixelSize: Mpc.fontPx; width: 84; anchors.verticalCenter: parent.verticalCenter }
                                    MpcSlider {
                                        id: slBrightness
                                        width: parent.width - 156
                                        from: -100
                                        to: 100
                                        stepSize: 1
                                        onMoved: { draft.brightness = Math.round(value); dialog.dirty = true }
                                    }
                                    Text {
                                        text: draft.brightness
                                        color: Mpc.textDim
                                        font.pixelSize: Mpc.fontSmallPx
                                        width: 44
                                        anchors.verticalCenter: parent.verticalCenter
                                    }
                                }
                                Row {
                                    width: parent.width
                                    spacing: 8
                                    Text { text: qsTr("饱和度"); color: Mpc.text; font.pixelSize: Mpc.fontPx; width: 84; anchors.verticalCenter: parent.verticalCenter }
                                    MpcSlider {
                                        id: slSaturation
                                        width: parent.width - 156
                                        from: -100
                                        to: 100
                                        stepSize: 1
                                        onMoved: { draft.saturation = Math.round(value); dialog.dirty = true }
                                    }
                                    Text {
                                        text: draft.saturation
                                        color: Mpc.textDim
                                        font.pixelSize: Mpc.fontSmallPx
                                        width: 44
                                        anchors.verticalCenter: parent.verticalCenter
                                    }
                                }
                                Row {
                                    width: parent.width
                                    spacing: 8
                                    Text { text: qsTr("色调映射"); color: Mpc.text; font.pixelSize: Mpc.fontPx; width: 84; anchors.verticalCenter: parent.verticalCenter }
                                    MpcComboBox {
                                        id: comboTone
                                        width: parent.width - 100
                                        model: dialog.toneNames
                                        onActivated: {
                                            draft.toneMapping = dialog.toneValues[index]
                                            dialog.dirty = true
                                        }
                                    }
                                }
                                Row {
                                    width: parent.width
                                    spacing: 8
                                    Text { text: qsTr("抖动"); color: Mpc.text; font.pixelSize: Mpc.fontPx; width: 84; anchors.verticalCenter: parent.verticalCenter }
                                    MpcComboBox {
                                        id: comboDither
                                        width: parent.width - 100
                                        model: dialog.ditherNames
                                        onActivated: {
                                            draft.dither = dialog.ditherValues[index]
                                            dialog.dirty = true
                                        }
                                    }
                                }
                            }

                            Item { width: 1; height: 1 }
                        }
                    }
                }

                // ---------- 音频 ----------
                Item {
                    Column {
                        anchors.fill: parent
                        spacing: 14

                        MpcGroupBox {
                            width: parent.width
                            title: qsTr("输出")
                            Row {
                                width: parent.width
                                spacing: 8
                                Text { text: qsTr("默认音量"); color: Mpc.text; font.pixelSize: Mpc.fontPx; width: 84; anchors.verticalCenter: parent.verticalCenter }
                                MpcSlider {
                                    id: slVolume
                                    width: parent.width - 144
                                    from: 0
                                    to: 100
                                    stepSize: 1
                                    onMoved: { draft.defaultVolume = Math.round(value); dialog.dirty = true }
                                }
                                Text {
                                    text: draft.defaultVolume + "%"
                                    color: Mpc.textDim
                                    font.pixelSize: Mpc.fontSmallPx
                                    width: 44
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                            }
                            MpcCheckBox {
                                id: cbMuted
                                text: qsTr("启动时静音")
                                onToggled: { draft.mutedOnStart = checked; dialog.dirty = true }
                            }
                        }

                        MpcGroupBox {
                            width: parent.width
                            title: qsTr("直通")
                            MpcCheckBox {
                                text: qsTr("音频直通（AC3 / DTS / TrueHD）")
                                enabled: false
                            }
                            Text {
                                width: parent.width
                                wrapMode: Text.WordWrap
                                text: qsTr("音频输出由 libmpv 按平台选择：Windows 使用 WASAPI，Linux 使用 PipeWire，Android 使用 AAudio。")
                                color: Mpc.textDim
                                font.pixelSize: Mpc.fontSmallPx
                            }
                        }

                        Item { width: 1; height: 1 }
                    }
                }

                // ---------- 字幕 ----------
                Item {
                    Column {
                        anchors.fill: parent
                        spacing: 14

                        MpcGroupBox {
                            width: parent.width
                            title: qsTr("字幕")
                            MpcCheckBox {
                                id: cbSubVisible
                                text: qsTr("默认显示字幕")
                                onToggled: { draft.subtitleVisible = checked; dialog.dirty = true }
                            }
                            Row {
                                width: parent.width
                                spacing: 8
                                Text { text: qsTr("字号"); color: Mpc.text; font.pixelSize: Mpc.fontPx; width: 84; anchors.verticalCenter: parent.verticalCenter }
                                MpcSlider {
                                    id: slSubSize
                                    width: parent.width - 144
                                    from: 20
                                    to: 100
                                    stepSize: 1
                                    onMoved: { draft.subtitleFontSize = Math.round(value); dialog.dirty = true }
                                }
                                Text {
                                    text: draft.subtitleFontSize
                                    color: Mpc.textDim
                                    font.pixelSize: Mpc.fontSmallPx
                                    width: 44
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                            }
                            Text {
                                width: parent.width
                                wrapMode: Text.WordWrap
                                text: qsTr("字幕由 libmpv（libass）渲染；HDR 模式下按 203 nits 参考白绘制。")
                                color: Mpc.textDim
                                font.pixelSize: Mpc.fontSmallPx
                            }
                        }

                        Item { width: 1; height: 1 }
                    }
                }

                // ---------- 界面 ----------
                Item {
                    Column {
                        anchors.fill: parent
                        spacing: 14

                        MpcGroupBox {
                            width: parent.width
                            title: qsTr("全屏")
                            Row {
                                width: parent.width
                                spacing: 8
                                Text { text: qsTr("自动隐藏控制条"); color: Mpc.text; font.pixelSize: Mpc.fontPx; width: 120; anchors.verticalCenter: parent.verticalCenter }
                                MpcSlider {
                                    id: slAutohide
                                    width: parent.width - 200
                                    from: 1000
                                    to: 10000
                                    stepSize: 500
                                    onMoved: { draft.autohideMs = Math.round(value); dialog.dirty = true }
                                }
                                Text {
                                    text: (draft.autohideMs / 1000).toFixed(1) + " s"
                                    color: Mpc.textDim
                                    font.pixelSize: Mpc.fontSmallPx
                                    width: 60
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                            }
                        }

                        MpcGroupBox {
                            width: parent.width
                            title: qsTr("语言")
                            Text { text: qsTr("简体中文"); color: Mpc.text; font.pixelSize: Mpc.fontPx }
                            Text {
                                width: parent.width
                                wrapMode: Text.WordWrap
                                text: qsTr("多语言界面计划在后续版本接入 Qt Linguist。")
                                color: Mpc.textDim
                                font.pixelSize: Mpc.fontSmallPx
                            }
                        }

                        Item { width: 1; height: 1 }
                    }
                }

                // ---------- 快捷键 ----------
                Item {
                    Column {
                        anchors.fill: parent
                        spacing: 8

                        Text {
                            text: qsTr("当前版本的默认快捷键（重绑定在后续版本提供）")
                            color: Mpc.textDim
                            font.pixelSize: Mpc.fontSmallPx
                        }

                        Rectangle {
                            width: parent.width
                            height: parent.height - 30
                            color: "#171717"
                            radius: 6
                            border.width: 1
                            border.color: Mpc.border

                            ListView {
                                anchors.fill: parent
                                anchors.margins: 4
                                clip: true
                                model: app.actionCatalog()
                                delegate: Rectangle {
                                    width: ListView.view.width
                                    height: app.hasTouch ? 36 : 26
                                    radius: 4
                                    color: index % 2 === 0 ? "#1D1D1D" : "transparent"
                                    Text {
                                        anchors.left: parent.left
                                        anchors.leftMargin: 8
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: modelData.name
                                        color: Mpc.text
                                        font.pixelSize: Mpc.fontPx
                                    }
                                    Text {
                                        anchors.right: parent.right
                                        anchors.rightMargin: 8
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: modelData.keys
                                        color: Mpc.textDim
                                        font.pixelSize: Mpc.fontPx
                                    }
                                }
                            }
                        }
                    }
                }

                // ---------- 关于 ----------
                Item {
                    Column {
                        anchors.fill: parent
                        spacing: 10
                        Text {
                            text: "cpAnyPlayer " + Qt.application.version
                            color: Mpc.text
                            font.pixelSize: 18
                            font.bold: true
                        }
                        Text {
                            width: parent.width
                            wrapMode: Text.WordWrap
                            text: qsTr("交互面：Qt 6 / QML（输入、文本输入、焦点、无障碍）。\n效果面：libmpv gpu-next（解码、缩放、HDR、音频）。\n业务代码不包含任何平台判断。")
                            color: Mpc.textDim
                            font.pixelSize: Mpc.fontPx
                        }
                        Text {
                            width: parent.width
                            wrapMode: Text.WordWrap
                            text: qsTr("许可：LGPL-2.1-or-later。Qt 以 LGPLv3 动态链接；libmpv 以 LGPL-2.1+ 动态链接。")
                            color: Mpc.textDim
                            font.pixelSize: Mpc.fontSmallPx
                        }
                        Item { width: 1; height: 1 }
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Text {
                Layout.fillWidth: true
                text: dialog.dirty ? qsTr("设置已修改") : ""
                color: Mpc.textDim
                font.pixelSize: Mpc.fontSmallPx
            }

            MpcButton {
                text: qsTr("确定")
                implicitWidth: 88
                onClicked: {
                    dialog.applyDraft()
                    dialog.close()
                }
            }
            MpcButton {
                text: qsTr("取消")
                implicitWidth: 88
                onClicked: dialog.close()
            }
            MpcButton {
                text: qsTr("应用")
                implicitWidth: 88
                enabled: dialog.dirty
                onClicked: dialog.applyDraft()
            }
        }
    }
}
