import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"
import "../components/options"
import "../components/ToolbarCatalog.js" as Toolbar
import Cpap.Theme 1.0

// MPC-HC 1:1 风格的选项面板。
// 可被 OptionsDialog（独立窗口）或 Main.qml（内嵌浮动面板）复用。
Item {
    id: panel

    property int initialPage: 0
    property int currentPage: 0
    // 窄屏（手机）：先显示分类列表，点开某页后只显示该页并可返回
    property bool showPageOnly: false
    readonly property bool narrow: width < 520
    readonly property bool dirty: draft.dirty
    // 供子控件绑定草稿对象（避免与子控件属性同名造成自引用）
    readonly property var draftRef: draft

    // 与 Main.qml 的窗口尺寸模式保持一致：只有动态窗口（桌面窗口化且未最大化）
    // 才允许 App 自行改变窗口大小，进而才能「画面跟随窗口比例」「侧板栏外扩」。
    // 由 Main.qml 传入真实模式；未传入时按平台条件兜底估计。
    property string windowSizeMode: ""
    readonly property bool dynamicWindow:
        windowSizeMode.length > 0
        ? windowSizeMode === "dynamic"
        : (app.windowChromeAvailable && !app.fullscreen && !app.embeddedUi)
    /// 当前 UI 布局（desktop / tablet / phone）：自动切换已移除，这里只做回显与手动切换
    property string uiLayout: "desktop"

    signal closeRequested()
    signal applied()

    // 页面索引（与 StackLayout 顺序一致）
    readonly property var pageOrder: [
        "player", "toolbar", "toolbarLayout", "theme", "formats", "keys",
        "mouse", "logo", "web", "playback", "output", "shaders", "fullscreen",
        "subtitles", "subStyle", "subMisc", "audio", "internalFilters",
        "externalFilters", "tweaks", "misc", "advanced"
    ]

    readonly property var scaleValues: ["ewa_lanczossharp", "spline36", "bicubic", "nearest"]
    readonly property var scaleLabels: ["EWA Lanczos Sharp", "Spline36", "Bicubic", "Nearest"]
    readonly property var dscaleValues: ["hermite", "catmull_rom", "mitchell", "lanczos", "spline36"]
    readonly property var dscaleLabels: ["Hermite", "Catmull-Rom", "Mitchell", "Lanczos", "Spline36"]
    readonly property var cscaleValues: ["bilinear", "bicubic", "spline36", "ewa_lanczos"]
    readonly property var cscaleLabels: ["Bilinear", "Bicubic", "Spline36", "EWA Lanczos"]
    readonly property var toneValues: ["bt.2390", "spline", "mobius", "clip"]
    readonly property var toneLabels: ["BT.2390", "Spline", "Mobius", "Clip"]
    readonly property var ditherValues: ["fruit", "ordered", "no"]
    readonly property var ditherLabels: ["Fruit", "Ordered", qsTr("关闭")]

    readonly property var treeNodes: [
        { key: "player", label: qsTr("播放器"), expanded: true, children: [
            { page: 0, label: qsTr("常规") },
            { page: 1, label: qsTr("工具栏") },
            { page: 2, label: qsTr("工具栏布局") },
            { page: 3, label: qsTr("主题") },
            { page: 4, label: qsTr("格式") },
            { page: 5, label: qsTr("快捷键") },
            { page: 6, label: qsTr("鼠标") },
            { page: 7, label: qsTr("标志") },
            { page: 8, label: qsTr("Web 界面") }
        ]},
        { key: "playback", label: qsTr("播放"), expanded: true, children: [
            { page: 9, label: qsTr("播放") },
            { page: 10, label: qsTr("输出") },
            { page: 11, label: qsTr("着色器") },
            { page: 12, label: qsTr("全屏") }
        ]},
        { key: "subtitles", label: qsTr("字幕"), expanded: true, children: [
            { page: 13, label: qsTr("字幕") },
            { page: 14, label: qsTr("默认样式") },
            { page: 15, label: qsTr("其它") }
        ]},
        { key: "filters", label: qsTr("滤镜"), expanded: true, children: [
            { page: 16, label: qsTr("音频切换器") },
            { page: 17, label: qsTr("内置滤镜") },
            { page: 18, label: qsTr("外部滤镜") }
        ]},
        { key: "tweaks", label: qsTr("微调"), page: 19 },
        { key: "misc", label: qsTr("其它"), page: 20 },
        { key: "advanced", label: qsTr("高级"), page: 21 }
    ]

    function pageTitle(p) {
        const names = [
            qsTr("常规"), qsTr("工具栏"), qsTr("工具栏布局"), qsTr("主题"),
            qsTr("格式"), qsTr("快捷键"), qsTr("鼠标"), qsTr("标志"), qsTr("Web 界面"),
            qsTr("播放"), qsTr("输出"), qsTr("着色器"), qsTr("全屏"),
            qsTr("字幕"), qsTr("默认样式"), qsTr("其它"),
            qsTr("音频切换器"), qsTr("内置滤镜"), qsTr("外部滤镜"),
            qsTr("微调"), qsTr("其它"), qsTr("高级")
        ]
        return names[p] !== undefined ? names[p] : ""
    }

    function selectPage(page) {
        const p = Math.max(0, Math.min(pageOrder.length - 1, page))
        currentPage = p
        tree.revealPage(p)
        if (narrow)
            showPageOnly = true
    }

    function narrowBack() {
        showPageOnly = false
        tree.forceActiveFocus()
    }

    function layoutSummary() {
        const list = Toolbar.ids(draft.toolbarLayout)
        const parts = []
        for (let i = 0; i < list.length; ++i)
            parts.push(Toolbar.label(list[i]))
        return parts.join("  ·  ")
    }

    function openAt(page) {
        loadDraft()
        const p = Math.max(0, Math.min(pageOrder.length - 1, page))
        currentPage = p
        tree.revealPage(p)
        showPageOnly = narrow && page > 0
        // 初始焦点放在树，避免 Enter 误触关闭按钮；已进入具体页面时不抢焦点。
        // 仅当所在窗口已经处于激活状态时才抢焦点，避免设置窗口抢主窗口的全局焦点。
        Qt.callLater(function () {
            if (panel.narrow && panel.showPageOnly)
                return
            const win = panel.Window.window
            if (win && win.active)
                tree.forceActiveFocus()
        })
    }

    // ---------------- 草稿 ----------------
    QtObject {
        id: draft

        property bool dirty: false
        function touch() { dirty = true }

        // 播放器 / 窗口
        property bool rememberPosition: true
        property bool rememberWindowPos: true
        property bool rememberWindowSize: true
        property bool titleBarFileName: true
        property bool keepAspectOnResize: false
        // 侧板栏呈现方式：docked（分屏）/ overlay（悬浮，失焦自动隐藏）
        property string sidePanelMode: "docked"
        // 侧板栏停靠侧：left（左侧）/ right（右侧）。只会启用其中一边。
        property string dockSide: "right"

        // 工具栏
        property string toolbarLayout: ""

        // 播放
        property int seekSmall: 5000
        property int seekLarge: 30000
        property int volumeStep: 5

        // 播放 · 进度条帧预览采样网格
        property string previewMode: "time"   // time | pixel | frame
        property int previewStepMs: 500
    property real previewScale: 1.0   // 预览气泡的相对大小（0.5~1.5 倍）
        property int previewStepPx: 10
        property int previewStepFps: 10

        // 视频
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
        property int debandIterations: 2
        property bool interpolation: false
        property bool deinterlace: true
        property bool sigmoidUpscaling: true
        property bool correctDownscaling: true
        property bool linearDownscaling: true
        property string shaders: ""
        property int debandThreshold: 32
        property real debandGrain: 0
        property string targetTrc: "auto"
        property real hue: 0
        // 硬件解码（CPU 占用的最大影响因素；auto-safe 在部分显卡/编码上会退回软解）
        property string hwdec: "auto-safe"

        // 全屏
        property int autohideMs: 3000

        // 字幕
        property bool subtitleVisible: true
        property int subtitleFontSize: 55
        property string subtitleFontFamily: "sans-serif"
        property string subtitlePrimaryColor: Mpc.lin("#FFFFFF")
        property string subtitleOutlineColor: Mpc.lin("#000000")
        property int subtitleOutlineWidth: 2
        property int subtitleShadow: 0
        property bool subtitleBold: false
        property bool subtitleItalic: false
        property string subtitleAlignment: "2"
        property string subtitleRenderScale: "2"

        // 音频
        property int defaultVolume: 100
        property bool mutedOnStart: false

        // 界面模式
        property string uiMode: "window"
        property bool webEnabled: false
        property bool assStyle: true
    }

    function loadDraft() {
        draft.rememberPosition = app.settings.get("playback/rememberPosition", true)
        draft.rememberWindowPos = app.settings.get("ui/rememberWindowPos", true)
        draft.rememberWindowSize = app.settings.get("ui/rememberWindowSize", true)
        draft.titleBarFileName = app.settings.get("ui/titleBarFileName", true)
        draft.keepAspectOnResize = app.settings.get("ui/keepAspectOnResize", false)
        draft.sidePanelMode = app.settings.get("ui/sidePanelMode", "docked")
        draft.dockSide = app.dockSide

        draft.toolbarLayout = app.settings.get("ui/toolbar/layout", Toolbar.defaultLayout)

        draft.seekSmall = app.settings.get("playback/seekSmall", 5000)
        draft.seekLarge = app.settings.get("playback/seekLarge", 30000)
        draft.volumeStep = app.settings.get("playback/volumeStep", 5)
        draft.previewMode = app.settings.get("ui/previewMode", "time")
        draft.previewStepMs = app.settings.get("ui/previewStepMs", 500)
        draft.previewScale = parseFloat(app.settings.get("ui/previewScale", "1.0"))
        draft.previewStepPx = app.settings.get("ui/previewStepPx", 10)
        draft.previewStepFps = app.settings.get("ui/previewStepFps", 10)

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
        draft.debandIterations = app.settings.get("video/debandIterations", 2)
        draft.interpolation = app.settings.get("video/interpolation", false)
        draft.deinterlace = app.settings.get("video/deinterlace", true)
        draft.sigmoidUpscaling = app.settings.get("video/sigmoidUpscaling", true)
        draft.correctDownscaling = app.settings.get("video/correctDownscaling", true)
        draft.linearDownscaling = app.settings.get("video/linearDownscaling", true)
        draft.shaders = app.settings.get("video/glslShaders", "")
        draft.debandThreshold = app.settings.get("video/debandThreshold", 32)
        draft.debandGrain = app.settings.get("video/debandGrain", 0)
        draft.hwdec = app.settings.get("video/hwdec", "auto-safe")
        draft.targetTrc = app.settings.get("video/targetTrc", "auto")
        draft.hue = app.settings.get("video/hue", 0)

        draft.autohideMs = app.settings.get("ui/autohideMs", 3000)

        draft.subtitleVisible = app.settings.get("subtitles/visible", true)
        draft.subtitleFontSize = app.settings.get("subtitles/fontSize", 55)
        draft.subtitleFontFamily = app.settings.get("subtitles/fontFamily", "sans-serif")
        draft.subtitlePrimaryColor = app.settings.get("subtitles/primaryColor", Mpc.lin("#FFFFFF"))
        draft.subtitleOutlineColor = app.settings.get("subtitles/outlineColor", Mpc.lin("#000000"))
        draft.subtitleOutlineWidth = app.settings.get("subtitles/outlineWidth", 2)
        draft.subtitleShadow = app.settings.get("subtitles/shadow", 0)
        draft.subtitleBold = app.settings.get("subtitles/bold", false)
        draft.subtitleItalic = app.settings.get("subtitles/italic", false)
        draft.subtitleAlignment = String(app.settings.get("subtitles/alignment", 2))
        draft.subtitleRenderScale = String(app.settings.get("subtitles/renderScale", 2.0))

        draft.defaultVolume = Math.round(app.settings.get("audio/volume", 100))
        draft.mutedOnStart = app.settings.get("audio/muted", false)

        draft.uiMode = app.uiMode

        draft.dirty = false
    }

    function applyDraft() {
        app.settings.set("playback/rememberPosition", draft.rememberPosition)
        app.settings.set("ui/rememberWindowPos", draft.rememberWindowPos)
        app.settings.set("ui/rememberWindowSize", draft.rememberWindowSize)
        app.settings.set("ui/titleBarFileName", draft.titleBarFileName)
        app.settings.set("ui/keepAspectOnResize", draft.keepAspectOnResize)
        app.settings.set("ui/sidePanelMode", draft.sidePanelMode)
        // 停靠侧走 app.dockSide：它会立刻通知主窗体重排面板占位
        app.dockSide = draft.dockSide

        app.settings.set("ui/toolbar/layout",
                          draft.toolbarLayout.length > 0 ? draft.toolbarLayout : Toolbar.defaultLayout)

        app.settings.set("playback/seekSmall", draft.seekSmall)
        app.settings.set("playback/seekLarge", draft.seekLarge)
        app.settings.set("playback/volumeStep", draft.volumeStep)
        app.settings.set("ui/previewMode", draft.previewMode)
        app.settings.set("ui/previewStepMs", draft.previewStepMs)
        app.settings.set("ui/previewScale", draft.previewScale)
        app.settings.set("ui/previewStepPx", draft.previewStepPx)
        app.settings.set("ui/previewStepFps", draft.previewStepFps)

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
        app.settings.set("video/debandIterations", draft.debandIterations)
        app.settings.set("video/interpolation", draft.interpolation)
        app.settings.set("video/deinterlace", draft.deinterlace)
        app.settings.set("video/sigmoidUpscaling", draft.sigmoidUpscaling)
        app.settings.set("video/correctDownscaling", draft.correctDownscaling)
        app.settings.set("video/linearDownscaling", draft.linearDownscaling)
        app.settings.set("video/glslShaders", draft.shaders)
        app.settings.set("video/debandThreshold", draft.debandThreshold)
        app.settings.set("video/debandGrain", draft.debandGrain)
        app.settings.set("video/hwdec", draft.hwdec)
        app.settings.set("video/hue", draft.hue)

        app.settings.set("ui/autohideMs", draft.autohideMs)
        app.settings.set("subtitles/visible", draft.subtitleVisible)
        app.settings.set("subtitles/fontSize", draft.subtitleFontSize)
        app.settings.set("subtitles/fontFamily", draft.subtitleFontFamily)
        app.settings.set("subtitles/primaryColor", draft.subtitlePrimaryColor)
        app.settings.set("subtitles/outlineColor", draft.subtitleOutlineColor)
        app.settings.set("subtitles/outlineWidth", draft.subtitleOutlineWidth)
        app.settings.set("subtitles/shadow", draft.subtitleShadow)
        app.settings.set("subtitles/bold", draft.subtitleBold)
        app.settings.set("subtitles/italic", draft.subtitleItalic)
        app.settings.set("subtitles/alignment", parseInt(draft.subtitleAlignment))
        app.settings.set("subtitles/renderScale", parseFloat(draft.subtitleRenderScale))
        app.settings.set("audio/volume", draft.defaultVolume)
        app.settings.set("audio/muted", draft.mutedOnStart)
        app.settings.sync()

        app.autohideMs = draft.autohideMs
        app.applySubtitleStyle({
            fontFamily: draft.subtitleFontFamily,
            fontSize: draft.subtitleFontSize,
            primaryColor: draft.subtitlePrimaryColor,
            outlineColor: draft.subtitleOutlineColor,
            outlineWidth: draft.subtitleOutlineWidth,
            shadow: draft.subtitleShadow,
            bold: draft.subtitleBold,
            italic: draft.subtitleItalic,
            alignment: parseInt(draft.subtitleAlignment),
            renderScale: parseFloat(draft.subtitleRenderScale)
        }, draft.subtitleVisible)
        app.player.setVolume(draft.defaultVolume)
        app.player.setMuted(draft.mutedOnStart)
        app.applyVideoSettings()
        app.setVideoOption("glsl-shaders", draft.shaders)

        if (app.uiMode !== draft.uiMode)
            app.uiMode = draft.uiMode

        draft.dirty = false
        panel.applied()
    }

    Shortcut {
        sequences: ["Esc"]
        context: Qt.WindowShortcut
        onActivated: panel.closeRequested()
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 10
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 8

            // 左侧树（窄屏时作为分类列表整宽显示）
            Rectangle {
                Layout.preferredWidth: panel.narrow ? 0
                                                    : (panel.width < 620 ? 156 : 208)
                Layout.fillWidth: panel.narrow
                Layout.fillHeight: true
                visible: !panel.narrow || !panel.showPageOnly
                color: Mpc.lin("#171717")
                radius: app.ui.radius
                border.width: 1
                border.color: Mpc.border

                MpcTree {
                    id: tree
                    anchors.fill: parent
                    anchors.margins: 4
                    nodes: panel.treeNodes
                    currentPage: panel.currentPage
                    onPageActivated: function (page) { panel.selectPage(page) }
                }
            }

            // 右侧页面
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: !panel.narrow || panel.showPageOnly
                color: Mpc.lin("#1B1B1B")
                radius: app.ui.radius
                border.width: 1
                border.color: Mpc.border

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 6

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        MpcButton {
                            visible: panel.narrow
                            text: qsTr("← 返回")
                            implicitWidth: 88
                            onClicked: panel.narrowBack()
                        }

                        Text {
                            Layout.fillWidth: true
                            text: panel.pageTitle(panel.currentPage)
                            color: Mpc.text
                            font.pixelSize: Mpc.titlePx
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 1
                        color: Mpc.border
                    }

                    StackLayout {
                        id: pageStack
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        currentIndex: panel.currentPage

                        // ---------- 0 常规 ----------
                        Item {
                            ScrollView {
                                id: sc0
                                anchors.fill: parent
                                clip: true
                                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                                contentWidth: availableWidth

                                Column {
                                    width: sc0.availableWidth - 4
                                    topPadding: 10
                                    spacing: 14

                                    MpcGroupBox {
                                        width: parent.width
                                        title: qsTr("播放器")

                                        OptCheck {
                                            text: qsTr("记住每个文件的播放位置")
                                            draft: panel.draftRef
                                            key: "rememberPosition"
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
                                        title: qsTr("窗口")

                                        // UI 布局形态：自动切换（按窗口短边判定桌面/平板/手机）已移除，
                                        // 现在显式选择，方便逐个形态验证 UI
                                        OptRow {
                                            label: qsTr("UI 布局")
                                            MpcComboBox {
                                                Layout.preferredWidth: 300
                                                model: [qsTr("桌面"), qsTr("平板"), qsTr("手机")]
                                                currentIndex: {
                                                    const v = panel.uiLayout
                                                    return v === "phone" ? 2 : (v === "tablet" ? 1 : 0)
                                                }
                                                onActivated: function (index) {
                                                    app.settings.set("ui/layoutMode",
                                                        index === 2 ? "phone"
                                                                    : (index === 1 ? "tablet" : "desktop"))
                                                }
                                            }
                                        }
                                        Text {
                                            width: parent.width
                                            wrapMode: Text.WordWrap
                                            text: qsTr("自动切换已停用，布局由这里手动指定（便于测试）："
                                                       + "桌面 = 浮动设置面板；平板 = 停靠设置面板；"
                                                       + "手机 = 设置页全屏单页、且不显示两侧板栏。")
                                            color: Mpc.textDim
                                            font.pixelSize: Mpc.fontSmallPx
                                        }

                                        // 显式呈现当前窗口尺寸模式：决定哪些能力可用
                                        OptRow {
                                            label: qsTr("尺寸模式")
                                            Text {
                                                text: panel.dynamicWindow
                                                      ? qsTr("动态（App 可自行改变窗口大小）")
                                                      : qsTr("固定（由系统界面合成器决定）")
                                                color: panel.dynamicWindow ? Mpc.text : Mpc.textDim
                                                font.pixelSize: Mpc.fontPx
                                            }
                                        }
                                        Text {
                                            width: parent.width
                                            wrapMode: Text.WordWrap
                                            text: qsTr("窗口化且未最大化时为动态模式；最大化、全屏、Android 窗口/分屏/全屏"
                                                       + "时由系统固定，App 无权增减窗口尺寸。画面跟随窗口比例、侧板栏外扩"
                                                       + "只在动态模式下可用，固定模式只能让画面在区域内适配（留黑边）"
                                                       + "或让侧板栏挤占画面。")
                                            color: Mpc.textDim
                                            font.pixelSize: Mpc.fontSmallPx
                                        }

                                        OptCheck {
                                            text: qsTr("记住窗口位置")
                                            draft: panel.draftRef
                                            key: "rememberWindowPos"
                                        }
                                        OptCheck {
                                            text: qsTr("记住窗口大小")
                                            draft: panel.draftRef
                                            key: "rememberWindowSize"
                                        }
                                        OptCheck {
                                            text: qsTr("在标题栏显示文件名")
                                            draft: panel.draftRef
                                            key: "titleBarFileName"
                                        }
                                        OptCheck {
                                            text: qsTr("调整窗口大小时保持画面比例（仅动态模式）")
                                            draft: panel.draftRef
                                            key: "keepAspectOnResize"
                                            // 固定窗口尺寸下 App 无权改窗口大小，该选项无从生效
                                            readOnly: !panel.dynamicWindow
                                        }
                                        Text {
                                            visible: !panel.dynamicWindow
                                            width: parent.width
                                            wrapMode: Text.WordWrap
                                            text: qsTr("当前为固定窗口尺寸模式，该选项不生效。")
                                            color: Mpc.textDim
                                            font.pixelSize: Mpc.fontSmallPx
                                        }

                                        OptRow {
                                            label: qsTr("圆角")
                                            RowLayout {
                                                spacing: 10

                                                MpcCheckBox {
                                                    text: qsTr("启用圆角（全 UI 统一）")
                                                    checked: app.ui.rounded
                                                    onToggled: app.ui.rounded = checked
                                                }
                                                Slider {
                                                    Layout.preferredWidth: 160
                                                    from: 0
                                                    to: 24
                                                    stepSize: 1
                                                    enabled: app.ui.rounded
                                                    value: app.ui.cornerRadius.value
                                                    onMoved: app.ui.cornerRadius.value = Math.round(value)
                                                }
                                                Text {
                                                    text: app.ui.cornerRadius.value + " px"
                                                    color: app.ui.rounded ? Mpc.text : Mpc.textDisabled
                                                    font.pixelSize: Mpc.fontPx
                                                }
                                            }
                                        }
                                        Text {
                                            width: parent.width
                                            wrapMode: Text.WordWrap
                                            text: qsTr("一个半径管全 UI：主窗体、侧板栏、按钮、菜单、输入框都用它；"
                                                       + "主窗体为直角时所有组件的圆角一起变成直角。"
                                                       + "主窗体圆角由窗口区域裁出来，圆角外侧是真正透明的（能透出桌面）。")
                                            color: Mpc.textDim
                                            font.pixelSize: Mpc.fontSmallPx
                                        }

                                        OptRow {
                                            label: qsTr("侧板栏位置")
                                            OptCombo {
                                                draft: panel.draftRef
                                                key: "dockSide"
                                                values: ["left", "right"]
                                                labels: [qsTr("左侧"), qsTr("右侧")]
                                                Layout.preferredWidth: 200
                                            }
                                            Text {
                                                text: qsTr("另一侧不显示")
                                                color: Mpc.textDim
                                                font.pixelSize: Mpc.fontSmallPx
                                            }
                                        }

                                        OptRow {
                                            label: qsTr("侧板栏显示")
                                            OptCombo {
                                                draft: panel.draftRef
                                                key: "sidePanelMode"
                                                values: ["docked", "overlay"]
                                                labels: [qsTr("分屏（占据窗口内空间）"),
                                                         qsTr("悬浮（浮在画面上，失焦自动隐藏）")]
                                                Layout.preferredWidth: 300
                                            }
                                        }
                                        Text {
                                            width: parent.width
                                            wrapMode: Text.WordWrap
                                            text: qsTr("分屏：动态模式下窗口向该侧变宽，画面尺寸不变；"
                                                       + "固定模式下窗口改不了，面板只能挤占画面。"
                                                       + "悬浮：面板浮在画面之上，点面板以外的地方即收起。")
                                            color: Mpc.textDim
                                            font.pixelSize: Mpc.fontSmallPx
                                        }
                                    }

                                    MpcGroupBox {
                                        width: parent.width
                                        title: qsTr("语言")

                                        OptRow {
                                            label: qsTr("界面语言")
                                            ComboBox {
                                                id: languageCombo
                                                Layout.preferredWidth: 300
                                                implicitHeight: app.hasTouch ? 38 : 28
                                                font.pixelSize: Mpc.fontPx
                                                model: app.i18n.availableLanguages
                                                textRole: ""

                                                function syncIndex() {
                                                    const list = app.i18n.availableLanguages
                                                    const idx = list.indexOf(app.i18n.language)
                                                    currentIndex = idx < 0 ? 0 : idx
                                                }
                                                Component.onCompleted: syncIndex()
                                                Connections {
                                                    target: app.i18n
                                                    function onLanguageChanged() { languageCombo.syncIndex() }
                                                }
                                                displayText: app.i18n.displayName(currentText)
                                                onActivated: app.i18n.language = app.i18n.availableLanguages[index]

                                                palette.window: Mpc.lin("#1A1A1A")
                                                palette.text: Mpc.text
                                                palette.buttonText: Mpc.text
                                                palette.button: Mpc.lin("#1A1A1A")
                                                palette.mid: Mpc.border
                                                palette.highlight: Mpc.highlight
                                                palette.highlightedText: Mpc.highlightText
                                                background: Rectangle {
                                                    color: Mpc.lin("#1A1A1A")
                                                    radius: app.ui.radius
                                                    border.width: 1
                                                    border.color: languageCombo.activeFocus ? Mpc.accent : Mpc.border
                                                }
                                                contentItem: Text {
                                                    leftPadding: 8
                                                    text: languageCombo.displayText
                                                    color: Mpc.text
                                                    font: languageCombo.font
                                                    verticalAlignment: Text.AlignVCenter
                                                    elide: Text.ElideRight
                                                }
                                                delegate: ItemDelegate {
                                                    width: languageCombo.width
                                                    highlighted: languageCombo.highlightedIndex === index
                                                    contentItem: Text {
                                                        leftPadding: 8
                                                        text: app.i18n.displayName(modelData)
                                                        color: highlighted ? Mpc.highlightText : Mpc.text
                                                        font.pixelSize: Mpc.fontPx
                                                        verticalAlignment: Text.AlignVCenter
                                                    }
                                                    background: Rectangle {
                                                        color: highlighted ? Mpc.highlight : "transparent"
                                                    }
                                                }
                                                popup.popupType: Popup.Item
                                                popup.background: Rectangle {
                                                    implicitWidth: languageCombo.width
                                                    color: Mpc.menuBg
                                                    radius: app.ui.radius
                                                    border.width: 1
                                                    border.color: Mpc.border
                                                }
                                            }
                                        }
                                        Text {
                                            width: parent.width
                                            wrapMode: Text.WordWrap
                                            text: qsTr("切换后立即生效并保存。新增语言：在程序目录 translations/ 下放 "
                                                       + "<语言代码>.json（{\"原文\": \"译文\"}）即可出现在这个列表里；"
                                                       + "界面文案本身用 qsTr()，切换语言后由 Qt 的 QTranslator 重译。")
                                            color: Mpc.textDim
                                            font.pixelSize: Mpc.fontSmallPx
                                        }
                                    }

                                    OptPlaceholder {
                                        text: qsTr("MPC-HC 的“允许多个实例”“托盘图标”“保存历史记录”“启用封面”等选项在当前构建中尚未接入。")
                                    }
                                }
                            }
                        }

                        // ---------- 1 工具栏 ----------
                        Item {
                            ScrollView {
                                id: sc1
                                anchors.fill: parent
                                clip: true
                                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                                contentWidth: availableWidth

                                Column {
                                    width: sc1.availableWidth - 4
                                    topPadding: 10
                                    spacing: 14

                                    MpcGroupBox {
                                        width: parent.width
                                        title: qsTr("当前工具栏布局")

                                        Text {
                                            width: parent.width
                                            wrapMode: Text.WordWrap
                                            text: panel.layoutSummary()
                                            color: Mpc.text
                                            font.pixelSize: Mpc.fontPx
                                        }
                                        Text {
                                            width: parent.width
                                            wrapMode: Text.WordWrap
                                            text: qsTr("MPC-HC 的工具栏可自由增删按钮与分隔符、调整顺序。点击下方按钮进入布局编辑器。")
                                            color: Mpc.textDim
                                            font.pixelSize: Mpc.fontSmallPx
                                        }
                                        Row {
                                            spacing: 8

                                            MpcButton {
                                                text: qsTr("编辑布局…")
                                                onClicked: panel.selectPage(2)
                                            }
                                            MpcButton {
                                                text: qsTr("恢复默认")
                                                onClicked: {
                                                    draft.toolbarLayout = Toolbar.defaultLayout
                                                    draft.touch()
                                                }
                                            }
                                        }
                                    }

                                    Text {
                                        width: parent.width
                                        wrapMode: Text.WordWrap
                                        text: qsTr("窄屏（手机竖屏）下，后退/前进、音量等按钮会自动隐藏；打开文件、播放/暂停、停止等核心按钮始终显示。修改后点击“应用”生效。")
                                        color: Mpc.textDim
                                        font.pixelSize: Mpc.fontSmallPx
                                    }
                                }
                            }
                        }

                        // ---------- 2 工具栏布局 ----------
                        Item {
                            id: layoutPage

                            property var currentIds: []
                            property var availableIds: []
                            property int currentIndex: -1
                            property int availableIndex: -1

                            function availableFrom(cur) {
                                const out = []
                                for (let i = 0; i < Toolbar.items.length; ++i) {
                                    const id = Toolbar.items[i].id
                                    if (id === "sep" || id === "spacer" || cur.indexOf(id) < 0)
                                        out.push(id)
                                }
                                return out
                            }

                            function refresh() {
                                currentIds = Toolbar.ids(draft.toolbarLayout)
                                availableIds = availableFrom(currentIds)
                                if (currentIndex >= currentIds.length)
                                    currentIndex = currentIds.length - 1
                                if (availableIndex >= availableIds.length)
                                    availableIndex = availableIds.length - 1
                            }

                            function commit(list) {
                                draft.toolbarLayout = Toolbar.joined(list)
                                draft.touch()
                                refresh()
                            }

                            function addSelected() {
                                if (availableIndex < 0 || availableIndex >= availableIds.length) return
                                const list = Toolbar.ids(draft.toolbarLayout)
                                list.push(availableIds[availableIndex])
                                commit(list)
                                if (availableIndex >= availableIds.length)
                                    availableIndex = availableIds.length - 1
                            }

                            function removeSelected() {
                                if (currentIndex < 0 || currentIndex >= currentIds.length) return
                                const list = Toolbar.ids(draft.toolbarLayout)
                                list.splice(currentIndex, 1)
                                commit(list)
                            }

                            function move(delta) {
                                if (currentIndex < 0 || currentIndex >= currentIds.length) return
                                const to = currentIndex + delta
                                if (to < 0 || to >= currentIds.length) return
                                const list = Toolbar.ids(draft.toolbarLayout)
                                const tmp = list[currentIndex]
                                list[currentIndex] = list[to]
                                list[to] = tmp
                                currentIndex = to
                                commit(list)
                            }

                            function resetLayout() {
                                draft.toolbarLayout = Toolbar.defaultLayout
                                draft.touch()
                                currentIndex = -1
                                availableIndex = -1
                                refresh()
                            }

                            Component.onCompleted: refresh()

                            Connections {
                                target: panel
                                function onCurrentPageChanged() {
                                    if (panel.currentPage === 2) layoutPage.refresh()
                                }
                            }

                            ColumnLayout {
                                anchors.fill: parent
                                spacing: 8

                                Text {
                                    text: qsTr("可用按钮")
                                    color: Mpc.textDim
                                    font.pixelSize: Mpc.fontSmallPx
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    spacing: 8

                                    Rectangle {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        color: Mpc.lin("#171717")
                                        radius: app.ui.radius
                                        border.width: 1
                                        border.color: Mpc.border

                                        ListView {
                                            id: availableList
                                            anchors.fill: parent
                                            anchors.margins: 4
                                            clip: true
                                            model: layoutPage.availableIds
                                            currentIndex: layoutPage.availableIndex
                                            onCurrentIndexChanged: layoutPage.availableIndex = currentIndex

                                            delegate: Rectangle {
                                                id: availableItem
                                                required property string modelData
                                                required property int index

                                                width: availableList.width
                                                height: app.hasTouch ? 36 : 28
                                                radius: app.ui.radius
                                                color: ListView.isCurrentItem ? Mpc.highlight
                                                                              : (availableHover.hovered ? Mpc.lin("#262626") : "transparent")

                                                HoverHandler { id: availableHover }

                                                Text {
                                                    anchors.left: parent.left
                                                    anchors.leftMargin: 8
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    width: parent.width - 16
                                                    text: Toolbar.label(availableItem.modelData)
                                                    color: ListView.isCurrentItem ? Mpc.highlightText : Mpc.text
                                                    font.pixelSize: Mpc.fontPx
                                                    elide: Text.ElideRight
                                                }

                                                MouseArea {
                                                    anchors.fill: parent
                                                    onClicked: availableList.currentIndex = availableItem.index
                                                }
                                            }
                                        }
                                    }

                                    ColumnLayout {
                                        spacing: 6

                                        MpcButton {
                                            text: qsTr("添加 →")
                                            implicitWidth: 104
                                            enabled: layoutPage.availableIndex >= 0
                                            onClicked: layoutPage.addSelected()
                                        }
                                        MpcButton {
                                            text: qsTr("← 移除")
                                            implicitWidth: 104
                                            enabled: layoutPage.currentIndex >= 0
                                            onClicked: layoutPage.removeSelected()
                                        }
                                        Item { Layout.preferredHeight: 6 }
                                        MpcButton {
                                            text: qsTr("上移")
                                            implicitWidth: 104
                                            enabled: layoutPage.currentIndex > 0
                                            onClicked: layoutPage.move(-1)
                                        }
                                        MpcButton {
                                            text: qsTr("下移")
                                            implicitWidth: 104
                                            enabled: layoutPage.currentIndex >= 0
                                                     && layoutPage.currentIndex < layoutPage.currentIds.length - 1
                                            onClicked: layoutPage.move(1)
                                        }
                                        Item { Layout.fillHeight: true }
                                        MpcButton {
                                            text: qsTr("恢复默认")
                                            implicitWidth: 104
                                            onClicked: layoutPage.resetLayout()
                                        }
                                    }

                                    Rectangle {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        color: Mpc.lin("#171717")
                                        radius: app.ui.radius
                                        border.width: 1
                                        border.color: Mpc.border

                                        ListView {
                                            id: currentList
                                            anchors.fill: parent
                                            anchors.margins: 4
                                            clip: true
                                            model: layoutPage.currentIds
                                            currentIndex: layoutPage.currentIndex
                                            onCurrentIndexChanged: layoutPage.currentIndex = currentIndex

                                            delegate: Rectangle {
                                                id: currentItem
                                                required property string modelData
                                                required property int index

                                                width: currentList.width
                                                height: app.hasTouch ? 36 : 28
                                                radius: app.ui.radius
                                                color: ListView.isCurrentItem ? Mpc.highlight
                                                                              : (currentHover.hovered ? Mpc.lin("#262626") : "transparent")

                                                HoverHandler { id: currentHover }

                                                Text {
                                                    anchors.left: parent.left
                                                    anchors.leftMargin: 8
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    width: parent.width - 16
                                                    text: (currentItem.index + 1) + ". " + Toolbar.label(currentItem.modelData)
                                                    color: ListView.isCurrentItem ? Mpc.highlightText : Mpc.text
                                                    font.pixelSize: Mpc.fontPx
                                                    elide: Text.ElideRight
                                                }

                                                MouseArea {
                                                    anchors.fill: parent
                                                    onClicked: currentList.currentIndex = currentItem.index
                                                }
                                            }
                                        }
                                    }
                                }

                                Text {
                                    text: qsTr("可用按钮  →  当前按钮：选中左侧项目后点“添加”，或选中右侧项目后点“移除”。")
                                    color: Mpc.textDim
                                    font.pixelSize: Mpc.fontSmallPx
                                    wrapMode: Text.WordWrap
                                    Layout.fillWidth: true
                                }
                            }
                        }

                        // ---------- 3 主题 ----------
                        Item {
                            ScrollView {
                                id: sc3
                                anchors.fill: parent
                                clip: true
                                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                                contentWidth: availableWidth

                                Column {
                                    width: sc3.availableWidth - 4
                                    topPadding: 10
                                    spacing: 14

                                    MpcGroupBox {
                                        width: parent.width
                                        title: qsTr("界面主题")

                                        OptRow {
                                            label: qsTr("主题")
                                            MpcComboBox {
                                                Layout.preferredWidth: 200
                                                Layout.fillWidth: true
                                                model: [qsTr("深色（当前）"), qsTr("浅色"), qsTr("Windows 默认")]
                                                currentIndex: 0
                                                enabled: false
                                            }
                                        }
                                    }

                                    OptPlaceholder {
                                        text: qsTr("MPC-HC 允许在深色 / 浅色 / Windows 默认之间切换。当前构建仅提供深色主题，其它主题的界面位置已保留。")
                                    }
                                }
                            }
                        }

                        // ---------- 4 格式 ----------
                        Item {
                            ScrollView {
                                id: sc4
                                anchors.fill: parent
                                clip: true
                                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                                contentWidth: availableWidth

                                Column {
                                    width: sc4.availableWidth - 4
                                    topPadding: 10
                                    spacing: 14

                                    MpcGroupBox {
                                        width: parent.width
                                        title: qsTr("支持的文件格式")

                                        Grid {
                                            width: parent.width
                                            columns: 3
                                            columnSpacing: 12
                                            rowSpacing: 2

                                            Repeater {
                                                model: ["*.mp4", "*.mkv", "*.webm", "*.mov", "*.avi",
                                                        "*.ts", "*.flv", "*.m4v", "*.mp3", "*.flac",
                                                        "*.aac", "*.m4a", "*.wav", "*.ogg", "*.opus"]
                                                delegate: MpcCheckBox {
                                                    text: modelData
                                                    checked: true
                                                    enabled: false
                                                }
                                            }
                                        }
                                    }

                                    OptPlaceholder {
                                        text: qsTr("文件类型关联（Windows 注册表）未实现；格式能否播放由 FFmpeg 决定，此处为只读展示。")
                                    }
                                }
                            }
                        }

                        // ---------- 5 快捷键 ----------
                        Item {
                            ColumnLayout {
                                anchors.fill: parent
                                spacing: 6

                                Text {
                                    text: qsTr("默认快捷键（重绑定 UI 尚未实现，当前为只读）")
                                    color: Mpc.textDim
                                    font.pixelSize: Mpc.fontSmallPx
                                }

                                Rectangle {
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    color: Mpc.lin("#171717")
                                    radius: app.ui.radius
                                    border.width: 1
                                    border.color: Mpc.border

                                    ListView {
                                        anchors.fill: parent
                                        anchors.margins: 4
                                        clip: true
                                        model: app.actionCatalog()

                                        delegate: Rectangle {
                                            required property var modelData
                                            required property int index

                                            width: ListView.view.width
                                            height: 26
                                            radius: app.ui.radius
                                            color: index % 2 === 0 ? Mpc.lin("#1D1D1D") : "transparent"

                                            Text {
                                                anchors.left: parent.left
                                                anchors.leftMargin: 8
                                                anchors.verticalCenter: parent.verticalCenter
                                                text: modelData.group + " · " + modelData.name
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

                        // ---------- 6 鼠标 ----------
                        Item {
                            ScrollView {
                                id: sc6
                                anchors.fill: parent
                                clip: true
                                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                                contentWidth: availableWidth

                                Column {
                                    width: sc6.availableWidth - 4
                                    topPadding: 10
                                    spacing: 14

                                    MpcGroupBox {
                                        width: parent.width
                                        title: qsTr("默认鼠标操作")

                                        Repeater {
                                            model: [
                                                { k: qsTr("左键单击（画面）"), v: qsTr("播放 / 暂停") },
                                                { k: qsTr("左键双击（画面）"), v: qsTr("全屏 / 退出全屏") },
                                                { k: qsTr("右键（画面）"), v: qsTr("上下文菜单") },
                                                { k: qsTr("触摸长按"), v: qsTr("上下文菜单") },
                                                { k: qsTr("滚轮"), v: qsTr("音量 ±5%") },
                                                { k: qsTr("拖放文件"), v: qsTr("打开并播放") }
                                            ]
                                            delegate: OptRow {
                                                required property var modelData
                                                label: modelData.k
                                                Text {
                                                    text: modelData.v
                                                    color: Mpc.text
                                                    font.pixelSize: Mpc.fontPx
                                                }
                                            }
                                        }
                                    }

                                    OptPlaceholder {
                                        text: qsTr("MPC-HC 的鼠标按键 / 滚轮自定义映射尚未实现。")
                                    }
                                }
                            }
                        }

                        // ---------- 7 标志 ----------
                        Item {
                            ScrollView {
                                id: sc7
                                anchors.fill: parent
                                clip: true
                                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                                contentWidth: availableWidth

                                Column {
                                    width: sc7.availableWidth - 4
                                    topPadding: 10
                                    spacing: 14

                                    MpcGroupBox {
                                        width: parent.width
                                        title: qsTr("当前标志")
                                        Row {
                                            width: parent.width
                                            spacing: 12
                                            Image {
                                                source: "qrc:/app.png"
                                                sourceSize.width: 64
                                                width: 64
                                                height: 64
                                            }
                                            Text {
                                                width: parent.width - 76
                                                wrapMode: Text.WordWrap
                                                text: qsTr("应用图标来自内置资源（app.png）。")
                                                color: Mpc.textDim
                                                font.pixelSize: Mpc.fontSmallPx
                                            }
                                        }
                                    }

                                    OptPlaceholder {
                                        text: qsTr("自定义启动标志 / 背景图 / 空闲画面（MPC-HC 的 Logo 页）尚未实现。")
                                    }
                                }
                            }
                        }

                        // ---------- 8 Web 界面 ----------
                        Item {
                            ScrollView {
                                id: sc8
                                anchors.fill: parent
                                clip: true
                                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                                contentWidth: availableWidth

                                Column {
                                    width: sc8.availableWidth - 4
                                    topPadding: 10
                                    spacing: 14

                                    MpcGroupBox {
                                        width: parent.width
                                        title: qsTr("Web 服务器")

                                        OptRow {
                                            label: qsTr("监听地址")
                                            MpcTextField {
                                                Layout.fillWidth: true
                                                text: "0.0.0.0"
                                                enabled: false
                                            }
                                        }
                                        OptRow {
                                            label: qsTr("端口")
                                            MpcTextField {
                                                Layout.preferredWidth: 120
                                                text: "13579"
                                                enabled: false
                                            }
                                        }
                                        OptCheck {
                                            text: qsTr("启用 Web 界面")
                                            draft: panel.draftRef
                                            key: "webEnabled"
                                            readOnly: true
                                        }
                                    }

                                    OptPlaceholder {
                                        text: qsTr("MPC-HC 的 Web 远程控制界面尚未实现，控件位置已保留。")
                                    }
                                }
                            }
                        }

                        // ---------- 9 播放 ----------
                        Item {
                            ScrollView {
                                id: sc9
                                anchors.fill: parent
                                clip: true
                                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                                contentWidth: availableWidth

                                Column {
                                    width: sc9.availableWidth - 4
                                    topPadding: 10
                                    spacing: 14

                                    MpcGroupBox {
                                        width: parent.width
                                        title: qsTr("跳转")

                                        OptRow {
                                            label: qsTr("小步跳转")
                                            OptSlider {
                                                Layout.fillWidth: true
                                                draft: panel.draftRef
                                                key: "seekSmall"
                                                from: 1000
                                                to: 15000
                                                stepSize: 1000
                                            }
                                            Text {
                                                Layout.preferredWidth: 52
                                                text: (draft.seekSmall / 1000).toFixed(0) + " s"
                                                color: Mpc.textDim
                                                font.pixelSize: Mpc.fontSmallPx
                                            }
                                        }
                                        OptRow {
                                            label: qsTr("大步跳转")
                                            OptSlider {
                                                Layout.fillWidth: true
                                                draft: panel.draftRef
                                                key: "seekLarge"
                                                from: 5000
                                                to: 120000
                                                stepSize: 5000
                                            }
                                            Text {
                                                Layout.preferredWidth: 52
                                                text: (draft.seekLarge / 1000).toFixed(0) + " s"
                                                color: Mpc.textDim
                                                font.pixelSize: Mpc.fontSmallPx
                                            }
                                        }
                                    }

                                    MpcGroupBox {
                                        width: parent.width
                                        title: qsTr("音量")

                                        OptRow {
                                            label: qsTr("音量步进")
                                            OptSlider {
                                                Layout.fillWidth: true
                                                draft: panel.draftRef
                                                key: "volumeStep"
                                                from: 1
                                                to: 20
                                                stepSize: 1
                                            }
                                            Text {
                                                Layout.preferredWidth: 52
                                                text: draft.volumeStep + "%"
                                                color: Mpc.textDim
                                                font.pixelSize: Mpc.fontSmallPx
                                            }
                                        }
                                    }

                                    MpcGroupBox {
                                        width: parent.width
                                        title: qsTr("进度条帧预览")

                                        OptRow {
                                            label: qsTr("预览大小")
                                            OptSlider {
                                                Layout.fillWidth: true
                                                draft: panel.draftRef
                                                key: "previewScale"
                                                from: 0.5
                                                to: 1.5
                                                stepSize: 0.1
                                            }
                                            Text {
                                                Layout.preferredWidth: 52
                                                text: Math.round(draft.previewScale * 100) + " %"
                                                color: Mpc.textDim
                                                font.pixelSize: Mpc.fontSmallPx
                                            }
                                        }

                                        OptRow {
                                            label: qsTr("采样方式")
                                            OptCombo {
                                                Layout.fillWidth: true
                                                draft: panel.draftRef
                                                key: "previewMode"
                                                values: ["time", "pixel", "frame"]
                                                labels: [qsTr("按时间间隔（如 0.5 s 一格）"),
                                                         qsTr("按像素间隔（如 10 px 一格）"),
                                                         qsTr("按帧率间隔（如 10 fps，每秒 10 格）")]
                                            }
                                        }

                                        OptRow {
                                            visible: draft.previewMode === "time"
                                            label: qsTr("时间间隔")
                                            OptSlider {
                                                Layout.fillWidth: true
                                                draft: panel.draftRef
                                                key: "previewStepMs"
                                                from: 100
                                                to: 2000
                                                stepSize: 100
                                            }
                                            Text {
                                                Layout.preferredWidth: 52
                                                text: (draft.previewStepMs / 1000).toFixed(1) + " s"
                                                color: Mpc.textDim
                                                font.pixelSize: Mpc.fontSmallPx
                                            }
                                        }

                                        OptRow {
                                            visible: draft.previewMode === "pixel"
                                            label: qsTr("像素间隔")
                                            OptSlider {
                                                Layout.fillWidth: true
                                                draft: panel.draftRef
                                                key: "previewStepPx"
                                                from: 1
                                                to: 40
                                                stepSize: 1
                                            }
                                            Text {
                                                Layout.preferredWidth: 52
                                                text: draft.previewStepPx + " px"
                                                color: Mpc.textDim
                                                font.pixelSize: Mpc.fontSmallPx
                                            }
                                        }

                                        OptRow {
                                            visible: draft.previewMode === "frame"
                                            label: qsTr("取样帧率")
                                            OptSlider {
                                                Layout.fillWidth: true
                                                draft: panel.draftRef
                                                key: "previewStepFps"
                                                from: 1
                                                to: 30
                                                stepSize: 1
                                            }
                                            Text {
                                                Layout.preferredWidth: 52
                                                text: draft.previewStepFps + " fps"
                                                color: Mpc.textDim
                                                font.pixelSize: Mpc.fontSmallPx
                                            }
                                        }

                                        Text {
                                            width: parent.width
                                            wrapMode: Text.WordWrap
                                            text: qsTr("缩略图下方的时间只会在网格点上取值：按时间 → 0:00:00.500 / 0:00:01.000；按像素 → 该像素对应的毫秒时间；按帧率 → 秒/帧号（如 0:02:16/3）。取样点越密越跟手，但每次取帧都要解码，建议 0.5 s 或 5~10 px。")
                                            color: Mpc.textDim
                                            font.pixelSize: Mpc.fontSmallPx
                                        }
                                    }

                                    OptPlaceholder {
                                        text: qsTr("MPC-HC 的“播放结束后动作”“自动播放下一文件”“暂停时最小化窗口”等选项尚未接入。")
                                    }
                                }
                            }
                        }

                        // ---------- 10 输出 ----------
                        Item {
                            ScrollView {
                                id: sc10
                                anchors.fill: parent
                                clip: true
                                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                                contentWidth: availableWidth

                                Column {
                                    width: sc10.availableWidth - 4
                                    topPadding: 10
                                    spacing: 14

                                    MpcGroupBox {
                                        width: parent.width
                                        title: qsTr("渲染 / HDR")

                                        OptRow {
                                            label: qsTr("硬件解码")
                                            OptCombo {
                                                Layout.fillWidth: true
                                                draft: panel.draftRef
                                                key: "hwdec"
                                                // 取值与显示名由平台给出（QML 里不写死平台专有名字）
                                                values: app.hwdecValues
                                                labels: app.hwdecLabels
                                            }
                                        }
                                        Text {
                                            width: parent.width
                                            wrapMode: Text.WordWrap
                                            text: qsTr("硬件解码不生效时会退回软件解码，CPU 占用明显升高。可在上方“硬件解码”状态处查看当前是否生效。")
                                            color: Mpc.textDim
                                            font.pixelSize: Mpc.fontSmallPx
                                        }

                                        Grid {
                                            columns: 2
                                            columnSpacing: 24
                                            rowSpacing: 6

                                            Text { text: qsTr("渲染后端"); color: Mpc.textDim; font.pixelSize: Mpc.fontPx }
                                            Text { text: app.backendName; color: Mpc.text; font.pixelSize: Mpc.fontPx }
                                            Text { text: qsTr("输出路径"); color: Mpc.textDim; font.pixelSize: Mpc.fontPx }
                                            Text {
                                                text: app.nativeVideo ? qsTr("原生窗口（HDR 直通）") : qsTr("Qt FBO / Surface（SDR/HDR 直通）")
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
                                            text: qsTr("HDR 直通走 Qt 的 HDR 交换链（scRGB 线性）；需要显示器开启 HDR。SDR 显示时由 libplacebo 自动 tone mapping。")
                                            color: Mpc.textDim
                                            font.pixelSize: Mpc.fontSmallPx
                                        }
                                        Text {
                                            width: parent.width
                                            wrapMode: Text.WordWrap
                                            text: qsTr("视频始终由 libplacebo（Vulkan）渲染，再交给 Qt 场景图合成 UI 浮层。")
                                            color: Mpc.textDim
                                            font.pixelSize: Mpc.fontSmallPx
                                        }
                                    }

                                    // UI 的 HDR 白点：只在线性 scRGB 交换链上才有意义（Windows + 显示器 HDR）。
                                    // 这里直接用 app 的属性（不走草稿），拖动即生效，方便边调边看。
                                    MpcGroupBox {
                                        width: parent.width
                                        visible: app.hdrUiSupported
                                        title: qsTr("界面亮度（HDR）")

                                        OptRow {
                                            label: qsTr("白点模式")
                                            ComboBox {
                                                Layout.fillWidth: true
                                                implicitHeight: app.hasTouch ? 34 : 24
                                                model: [qsTr("自动（跟随系统 SDR 白点 %1 nits）").arg(app.hdrUiAutoNits),
                                                        qsTr("手动（指定绝对值）"),
                                                        qsTr("关闭（按 SDR 基准 80 nits）")]
                                                currentIndex: app.hdrUiMode === "manual" ? 1
                                                              : (app.hdrUiMode === "off" ? 2 : 0)
                                                onActivated: function (index) {
                                                    app.hdrUiMode = index === 1 ? "manual"
                                                                   : (index === 2 ? "off" : "auto")
                                                }
                                            }
                                        }

                                        OptRow {
                                            visible: app.hdrUiMode === "manual"
                                            label: qsTr("UI 白点")
                                            Slider {
                                                Layout.fillWidth: true
                                                implicitHeight: app.hasTouch ? 32 : 22
                                                from: 80
                                                to: 600
                                                stepSize: 10
                                                value: app.hdrUiNits
                                                onMoved: app.hdrUiNits = value
                                            }
                                            Text {
                                                Layout.preferredWidth: 62
                                                text: app.hdrUiNits + " nits"
                                                color: Mpc.textDim
                                                font.pixelSize: Mpc.fontSmallPx
                                            }
                                        }

                                        Text {
                                            width: parent.width
                                            wrapMode: Text.WordWrap
                                            text: qsTr("当前生效：%1 nits。调大 = UI 更亮；关闭时 UI 按 80 nits（scRGB 基准）输出，颜色最接近 sRGB 参考但观感偏暗。视频亮度不受影响。")
                                                      .arg(app.hdrUiWhiteNits)
                                            color: Mpc.textDim
                                            font.pixelSize: Mpc.fontSmallPx
                                        }
                                    }

                                    MpcGroupBox {
                                        width: parent.width
                                        title: qsTr("缩放")

                                        OptRow {
                                            label: qsTr("上采样")
                                            OptCombo {
                                                Layout.fillWidth: true
                                                draft: panel.draftRef
                                                key: "scale"
                                                values: panel.scaleValues
                                                labels: panel.scaleLabels
                                            }
                                        }
                                        OptRow {
                                            label: qsTr("下采样")
                                            OptCombo {
                                                Layout.fillWidth: true
                                                draft: panel.draftRef
                                                key: "dscale"
                                                values: panel.dscaleValues
                                                labels: panel.dscaleLabels
                                            }
                                        }
                                        OptRow {
                                            label: qsTr("色度上采样")
                                            OptCombo {
                                                Layout.fillWidth: true
                                                draft: panel.draftRef
                                                key: "cscale"
                                                values: panel.cscaleValues
                                                labels: panel.cscaleLabels
                                            }
                                        }
                                        OptCheck {
                                            text: qsTr("线性光下采样（correct-downscaling）")
                                            draft: panel.draftRef
                                            key: "correctDownscaling"
                                        }
                                        OptCheck {
                                            text: qsTr("linear-downscaling")
                                            draft: panel.draftRef
                                            key: "linearDownscaling"
                                        }
                                        OptCheck {
                                            text: qsTr("S 曲线上采样（sigmoid-upscaling）")
                                            draft: panel.draftRef
                                            key: "sigmoidUpscaling"
                                        }
                                    }

                                    MpcGroupBox {
                                        width: parent.width
                                        title: qsTr("增强")

                                        OptRow {
                                            label: qsTr("锐化")
                                            OptSlider {
                                                Layout.fillWidth: true
                                                draft: panel.draftRef
                                                key: "sharpen"
                                                from: 0
                                                to: 1.5
                                                stepSize: 0.05
                                            }
                                            Text {
                                                Layout.preferredWidth: 44
                                                text: Number(draft.sharpen).toFixed(2)
                                                color: Mpc.textDim
                                                font.pixelSize: Mpc.fontSmallPx
                                            }
                                        }
                                        OptRow {
                                            label: qsTr("抗振铃")
                                            OptSlider {
                                                Layout.fillWidth: true
                                                draft: panel.draftRef
                                                key: "antiring"
                                                from: 0
                                                to: 1
                                                stepSize: 0.05
                                            }
                                            Text {
                                                Layout.preferredWidth: 44
                                                text: Number(draft.antiring).toFixed(2)
                                                color: Mpc.textDim
                                                font.pixelSize: Mpc.fontSmallPx
                                            }
                                        }
                                        OptCheck {
                                            text: qsTr("去色带（deband）")
                                            draft: panel.draftRef
                                            key: "deband"
                                        }
                                        OptRow {
                                            label: qsTr("去色带迭代")
                                            OptSlider {
                                                Layout.fillWidth: true
                                                draft: panel.draftRef
                                                key: "debandIterations"
                                                from: 1
                                                to: 4
                                                stepSize: 1
                                            }
                                            Text {
                                                Layout.preferredWidth: 44
                                                text: draft.debandIterations
                                                color: Mpc.textDim
                                                font.pixelSize: Mpc.fontSmallPx
                                            }
                                        }
                                        OptRow {
                                            label: qsTr("去色带阈值")
                                            OptSlider {
                                                Layout.fillWidth: true
                                                draft: panel.draftRef
                                                key: "debandThreshold"
                                                from: 0
                                                to: 256
                                                stepSize: 1
                                            }
                                            Text {
                                                Layout.preferredWidth: 44
                                                text: draft.debandThreshold
                                                color: Mpc.textDim
                                                font.pixelSize: Mpc.fontSmallPx
                                            }
                                        }
                                        OptRow {
                                            label: qsTr("去色带颗粒")
                                            OptSlider {
                                                Layout.fillWidth: true
                                                draft: panel.draftRef
                                                key: "debandGrain"
                                                from: 0
                                                to: 1
                                                stepSize: 0.01
                                            }
                                            Text {
                                                Layout.preferredWidth: 44
                                                text: Number(draft.debandGrain).toFixed(2)
                                                color: Mpc.textDim
                                                font.pixelSize: Mpc.fontSmallPx
                                            }
                                        }
                                        OptCheck {
                                            text: qsTr("插帧（interpolation）")
                                            draft: panel.draftRef
                                            key: "interpolation"
                                        }
                                        Text {
                                            width: parent.width
                                            wrapMode: Text.WordWrap
                                            text: qsTr("插帧会把每一帧按显示器刷新率重采样（24fps 在 120Hz 上等于 5 倍帧数），CPU / GPU 占用明显升高；觉得风扇吵或占用高时先关掉它。")
                                            color: Mpc.textDim
                                            font.pixelSize: Mpc.fontSmallPx
                                        }
                                        OptCheck {
                                            text: qsTr("自动去隔行（deinterlace）")
                                            draft: panel.draftRef
                                            key: "deinterlace"
                                        }
                                    }

                                    OptPlaceholder {
                                        text: qsTr("madVR 的“压缩伪影修复（RCA）”“降低振铃伪影”等专有滤镜在 libplacebo 中没有对应实现；当前以去色带、锐化、抗振铃作为替代。")
                                    }

                                    MpcGroupBox {
                                        width: parent.width
                                        title: qsTr("色彩")

                                        OptRow {
                                            label: qsTr("伽马")
                                            OptSlider {
                                                Layout.fillWidth: true
                                                draft: panel.draftRef
                                                key: "gamma"
                                                from: -100
                                                to: 100
                                                stepSize: 1
                                            }
                                            Text {
                                                Layout.preferredWidth: 44
                                                text: Math.round(draft.gamma)
                                                color: Mpc.textDim
                                                font.pixelSize: Mpc.fontSmallPx
                                            }
                                        }
                                        OptRow {
                                            label: qsTr("对比度")
                                            OptSlider {
                                                Layout.fillWidth: true
                                                draft: panel.draftRef
                                                key: "contrast"
                                                from: -100
                                                to: 100
                                                stepSize: 1
                                            }
                                            Text {
                                                Layout.preferredWidth: 44
                                                text: Math.round(draft.contrast)
                                                color: Mpc.textDim
                                                font.pixelSize: Mpc.fontSmallPx
                                            }
                                        }
                                        OptRow {
                                            label: qsTr("亮度")
                                            OptSlider {
                                                Layout.fillWidth: true
                                                draft: panel.draftRef
                                                key: "brightness"
                                                from: -100
                                                to: 100
                                                stepSize: 1
                                            }
                                            Text {
                                                Layout.preferredWidth: 44
                                                text: Math.round(draft.brightness)
                                                color: Mpc.textDim
                                                font.pixelSize: Mpc.fontSmallPx
                                            }
                                        }
                                        OptRow {
                                            label: qsTr("饱和度")
                                            OptSlider {
                                                Layout.fillWidth: true
                                                draft: panel.draftRef
                                                key: "saturation"
                                                from: -100
                                                to: 100
                                                stepSize: 1
                                            }
                                            Text {
                                                Layout.preferredWidth: 44
                                                text: Math.round(draft.saturation)
                                                color: Mpc.textDim
                                                font.pixelSize: Mpc.fontSmallPx
                                            }
                                        }
                                        OptRow {
                                            label: qsTr("色调映射")
                                            OptCombo {
                                                Layout.fillWidth: true
                                                draft: panel.draftRef
                                                key: "toneMapping"
                                                values: panel.toneValues
                                                labels: panel.toneLabels
                                            }
                                        }
                                        OptRow {
                                            label: qsTr("抖动")
                                            OptCombo {
                                                Layout.fillWidth: true
                                                draft: panel.draftRef
                                                key: "dither"
                                                values: panel.ditherValues
                                                labels: panel.ditherLabels
                                            }
                                        }
                                        OptRow {
                                            label: qsTr("伽马曲线")
                                            OptCombo {
                                                Layout.fillWidth: true
                                                draft: panel.draftRef
                                                key: "targetTrc"
                                                values: ["auto", "bt.1886", "srgb", "gamma2.2"]
                                                labels: [qsTr("自动"), "BT.1886", "sRGB", "Gamma 2.2"]
                                            }
                                        }
                                        OptRow {
                                            label: qsTr("色相")
                                            OptSlider {
                                                Layout.fillWidth: true
                                                draft: panel.draftRef
                                                key: "hue"
                                                from: -100
                                                to: 100
                                                stepSize: 1
                                            }
                                            Text {
                                                Layout.preferredWidth: 44
                                                text: Math.round(draft.hue)
                                                color: Mpc.textDim
                                                font.pixelSize: Mpc.fontSmallPx
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        // ---------- 11 着色器 ----------
                        Item {
                            ScrollView {
                                id: sc11
                                anchors.fill: parent
                                clip: true
                                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                                contentWidth: availableWidth

                                Column {
                                    width: sc11.availableWidth - 4
                                    topPadding: 10
                                    spacing: 14

                                    MpcGroupBox {
                                        width: parent.width
                                        title: qsTr("用户着色器")

                                        Text {
                                            width: parent.width
                                            wrapMode: Text.WordWrap
                                            text: qsTr("自定义着色器列表：当前渲染管线（libplacebo）尚未支持加载外部着色器，此项暂不生效。")
                                            color: Mpc.textDim
                                            font.pixelSize: Mpc.fontSmallPx
                                        }
                                        OptField {
                                            width: parent.width
                                            draft: panel.draftRef
                                            key: "shaders"
                                        }
                                        Row {
                                            spacing: 8
                                            MpcButton {
                                                text: qsTr("立即应用")
                                                onClicked: app.setVideoOption("glsl-shaders", draft.shaders)
                                            }
                                            MpcButton {
                                                text: qsTr("清空")
                                                onClicked: {
                                                    draft.shaders = ""
                                                    draft.touch()
                                                }
                                            }
                                        }
                                    }

                                    OptPlaceholder {
                                        text: qsTr("MPC-HC 的着色器预设列表与调试着色器功能未实现。")
                                    }
                                }
                            }
                        }

                        // ---------- 12 全屏 ----------
                        Item {
                            ScrollView {
                                id: sc12
                                anchors.fill: parent
                                clip: true
                                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                                contentWidth: availableWidth

                                Column {
                                    width: sc12.availableWidth - 4
                                    topPadding: 10
                                    spacing: 14

                                    MpcGroupBox {
                                        width: parent.width
                                        title: qsTr("全屏")

                                        OptRow {
                                            label: qsTr("自动隐藏控制条")
                                            OptSlider {
                                                Layout.fillWidth: true
                                                draft: panel.draftRef
                                                key: "autohideMs"
                                                from: 1000
                                                to: 10000
                                                stepSize: 500
                                            }
                                            Text {
                                                Layout.preferredWidth: 56
                                                text: (draft.autohideMs / 1000).toFixed(1) + " s"
                                                color: Mpc.textDim
                                                font.pixelSize: Mpc.fontSmallPx
                                            }
                                        }
                                        Text {
                                            width: parent.width
                                            wrapMode: Text.WordWrap
                                            text: qsTr("全屏时播放列表面板会自动隐藏；移动鼠标或触摸会重新显示控制条。")
                                            color: Mpc.textDim
                                            font.pixelSize: Mpc.fontSmallPx
                                        }
                                    }

                                    OptPlaceholder {
                                        text: qsTr("“在指定显示器上全屏”“切换显示模式 / 刷新率”等 MPC-HC 选项尚未实现。")
                                    }
                                }
                            }
                        }

                        // ---------- 13 字幕 ----------
                        Item {
                            ScrollView {
                                id: sc13
                                anchors.fill: parent
                                clip: true
                                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                                contentWidth: availableWidth

                                Column {
                                    width: sc13.availableWidth - 4
                                    topPadding: 10
                                    spacing: 14

                                    MpcGroupBox {
                                        width: parent.width
                                        title: qsTr("字幕")

                                        OptCheck {
                                            text: qsTr("默认显示字幕")
                                            draft: panel.draftRef
                                            key: "subtitleVisible"
                                        }
                                        OptRow {
                                            label: qsTr("字号")
                                            OptSlider {
                                                Layout.fillWidth: true
                                                draft: panel.draftRef
                                                key: "subtitleFontSize"
                                                from: 20
                                                to: 100
                                                stepSize: 1
                                            }
                                            Text {
                                                Layout.preferredWidth: 44
                                                text: draft.subtitleFontSize
                                                color: Mpc.textDim
                                                font.pixelSize: Mpc.fontSmallPx
                                            }
                                        }
                                        Text {
                                            width: parent.width
                                            wrapMode: Text.WordWrap
                                            text: qsTr("字幕由 libass 渲染为独立叠加层，与视频在同一趟 GPU 合成里输出（HDR 走同一条色彩管线）。")
                                            color: Mpc.textDim
                                            font.pixelSize: Mpc.fontSmallPx
                                        }
                                    }

                                    OptPlaceholder {
                                        text: qsTr("“自动加载同目录字幕”“字幕搜索与下载”“字幕数据库”等 MPC-HC 功能尚未实现。")
                                    }
                                }
                            }
                        }

                        // ---------- 14 默认样式 ----------
                        Item {
                            ScrollView {
                                id: sc14
                                anchors.fill: parent
                                clip: true
                                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                                contentWidth: availableWidth

                                Column {
                                    width: sc14.availableWidth - 4
                                    topPadding: 10
                                    spacing: 14

                                    MpcGroupBox {
                                        width: parent.width
                                        title: qsTr("默认样式")

                                        OptRow {
                                            label: qsTr("字体")
                                            OptCombo {
                                                Layout.fillWidth: true
                                                draft: panel.draftRef
                                                key: "subtitleFontFamily"
                                                values: app.subtitleFontFamilies()
                                                labels: values
                                            }
                                        }
                                        OptRow {
                                            label: qsTr("字号")
                                            OptSlider {
                                                Layout.fillWidth: true
                                                draft: panel.draftRef
                                                key: "subtitleFontSize"
                                                from: 20
                                                to: 100
                                                stepSize: 1
                                            }
                                            Text {
                                                Layout.preferredWidth: 44
                                                text: draft.subtitleFontSize
                                                color: Mpc.textDim
                                                font.pixelSize: Mpc.fontSmallPx
                                            }
                                        }
                                        OptRow {
                                            label: qsTr("文字颜色")
                                            MpcTextField {
                                                Layout.fillWidth: true
                                                text: draft.subtitlePrimaryColor
                                                placeholderText: Mpc.lin("#FFFFFF")
                                                onEditingFinished: {
                                                    draft.subtitlePrimaryColor = text
                                                    draft.touch()
                                                }
                                            }
                                        }
                                        OptRow {
                                            label: qsTr("描边颜色")
                                            MpcTextField {
                                                Layout.fillWidth: true
                                                text: draft.subtitleOutlineColor
                                                placeholderText: Mpc.lin("#000000")
                                                onEditingFinished: {
                                                    draft.subtitleOutlineColor = text
                                                    draft.touch()
                                                }
                                            }
                                        }
                                        OptRow {
                                            label: qsTr("描边宽度")
                                            OptSlider {
                                                Layout.fillWidth: true
                                                draft: panel.draftRef
                                                key: "subtitleOutlineWidth"
                                                from: 0
                                                to: 8
                                                stepSize: 1
                                            }
                                            Text {
                                                Layout.preferredWidth: 44
                                                text: draft.subtitleOutlineWidth
                                                color: Mpc.textDim
                                                font.pixelSize: Mpc.fontSmallPx
                                            }
                                        }
                                        OptRow {
                                            label: qsTr("阴影")
                                            OptSlider {
                                                Layout.fillWidth: true
                                                draft: panel.draftRef
                                                key: "subtitleShadow"
                                                from: 0
                                                to: 8
                                                stepSize: 1
                                            }
                                            Text {
                                                Layout.preferredWidth: 44
                                                text: draft.subtitleShadow
                                                color: Mpc.textDim
                                                font.pixelSize: Mpc.fontSmallPx
                                            }
                                        }
                                        OptRow {
                                            label: qsTr("位置")
                                            OptCombo {
                                                Layout.fillWidth: true
                                                draft: panel.draftRef
                                                key: "subtitleAlignment"
                                                values: ["2", "8", "5", "1", "3"]
                                                labels: [qsTr("底部居中"), qsTr("顶部居中"),
                                                         qsTr("画面中央"), qsTr("左下角"), qsTr("右下角")]
                                            }
                                        }
                                        OptCheck {
                                            text: qsTr("粗体")
                                            draft: panel.draftRef
                                            key: "subtitleBold"
                                        }
                                        OptCheck {
                                            text: qsTr("斜体")
                                            draft: panel.draftRef
                                            key: "subtitleItalic"
                                        }
                                        OptRow {
                                            label: qsTr("渲染倍数")
                                            OptCombo {
                                                Layout.fillWidth: true
                                                draft: panel.draftRef
                                                key: "subtitleRenderScale"
                                                values: ["1", "1.5", "2", "3"]
                                                labels: [qsTr("1x（跟随视频分辨率）"),
                                                         qsTr("1.5x"),
                                                         qsTr("2x（默认，字幕单独超采样）"),
                                                         qsTr("3x（更慢）")]
                                            }
                                        }
                                    }

                                    OptPlaceholder {
                                        text: qsTr("以上样式只作用于 SRT / 纯文本字幕；ASS/SSA 字幕按脚本自带的样式、动画与特效渲染（与 VSFilter 行为一致）。颜色写成 #RRGGBB。\n渲染倍数只放大字幕的画布：字幕先按 N 倍分辨率光栅化，再由 GPU 缩小叠加到视频上，视频渲染分辨率不变。")
                                    }
                                }
                            }
                        }

                        // ---------- 15 字幕其它 ----------
                        Item {
                            ScrollView {
                                id: sc15
                                anchors.fill: parent
                                clip: true
                                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                                contentWidth: availableWidth

                                Column {
                                    width: sc15.availableWidth - 4
                                    topPadding: 10
                                    spacing: 14

                                    OptPlaceholder {
                                        text: qsTr("字幕下载、在线搜索、语言优先级、字幕数据库等 MPC-HC 功能尚未实现。")
                                    }
                                }
                            }
                        }

                        // ---------- 16 音频切换器 ----------
                        Item {
                            ScrollView {
                                id: sc16
                                anchors.fill: parent
                                clip: true
                                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                                contentWidth: availableWidth

                                Column {
                                    width: sc16.availableWidth - 4
                                    topPadding: 10
                                    spacing: 14

                                    MpcGroupBox {
                                        width: parent.width
                                        title: qsTr("输出")

                                        OptRow {
                                            label: qsTr("默认音量")
                                            OptSlider {
                                                Layout.fillWidth: true
                                                draft: panel.draftRef
                                                key: "defaultVolume"
                                                from: 0
                                                to: 100
                                                stepSize: 1
                                            }
                                            Text {
                                                Layout.preferredWidth: 48
                                                text: draft.defaultVolume + "%"
                                                color: Mpc.textDim
                                                font.pixelSize: Mpc.fontSmallPx
                                            }
                                        }
                                        OptCheck {
                                            text: qsTr("启动时静音")
                                            draft: panel.draftRef
                                            key: "mutedOnStart"
                                        }
                                        Text {
                                            width: parent.width
                                            wrapMode: Text.WordWrap
                                            text: qsTr("音频输出按平台实现：Windows 使用 WASAPI（float32、独占优先）。")
                                            color: Mpc.textDim
                                            font.pixelSize: Mpc.fontSmallPx
                                        }
                                    }

                                    OptPlaceholder {
                                        text: qsTr("音频直通（AC3 / DTS / TrueHD）、声道映射、音频设备选择尚未实现。")
                                    }
                                }
                            }
                        }

                        // ---------- 17 内置滤镜 ----------
                        Item {
                            ScrollView {
                                id: sc17
                                anchors.fill: parent
                                clip: true
                                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                                contentWidth: availableWidth

                                Column {
                                    width: sc17.availableWidth - 4
                                    topPadding: 10
                                    spacing: 14

                                    MpcGroupBox {
                                        width: parent.width
                                        title: qsTr("内置解码器")

                                        Text {
                                            width: parent.width
                                            wrapMode: Text.WordWrap
                                            text: qsTr("以下解码器由 FFmpeg 内置提供，当前不可单独禁用：")
                                            color: Mpc.textDim
                                            font.pixelSize: Mpc.fontSmallPx
                                        }
                                        Grid {
                                            width: parent.width
                                            columns: 2
                                            columnSpacing: 12
                                            rowSpacing: 0

                                            Repeater {
                                                model: ["H.264 / AVC", "H.265 / HEVC", "AV1", "VP9",
                                                        "MPEG-2", "MPEG-4 ASP", "VC-1", "AAC",
                                                        "AC3 / E-AC3", "DTS", "TrueHD", "FLAC"]
                                                delegate: MpcCheckBox {
                                                    text: modelData
                                                    checked: true
                                                    enabled: false
                                                }
                                            }
                                        }
                                    }

                                    OptPlaceholder {
                                        text: qsTr("MPC-HC 的“按格式启用/禁用内置滤镜”“硬件解码黑名单”等选项未实现。")
                                    }
                                }
                            }
                        }

                        // ---------- 18 外部滤镜 ----------
                        Item {
                            ScrollView {
                                id: sc18
                                anchors.fill: parent
                                clip: true
                                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                                contentWidth: availableWidth

                                Column {
                                    width: sc18.availableWidth - 4
                                    topPadding: 10
                                    spacing: 14

                                    OptPlaceholder {
                                        text: qsTr("MPC-HC 的 DirectShow 外部滤镜列表不适用于本渲染管线（libplacebo），此页保留为占位界面。")
                                    }
                                }
                            }
                        }

                        // ---------- 19 微调 ----------
                        Item {
                            ScrollView {
                                id: sc19
                                anchors.fill: parent
                                clip: true
                                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                                contentWidth: availableWidth

                                Column {
                                    width: sc19.availableWidth - 4
                                    topPadding: 10
                                    spacing: 14

                                    MpcGroupBox {
                                        width: parent.width
                                        title: qsTr("当前实现说明")
                                        Text {
                                            width: parent.width
                                            wrapMode: Text.WordWrap
                                            text: qsTr("本构建使用 libplacebo/Vulkan 渲染，跳转步长、音量步进等常用微调已移到“播放”页。")
                                            color: Mpc.textDim
                                            font.pixelSize: Mpc.fontSmallPx
                                        }
                                    }

                                    OptPlaceholder {
                                        text: qsTr("MPC-HC 的“减少动效”“阻止显示器睡眠”“播放结束关闭”等选项尚未实现。")
                                    }
                                }
                            }
                        }

                        // ---------- 20 其它 ----------
                        Item {
                            ScrollView {
                                id: sc20
                                anchors.fill: parent
                                clip: true
                                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                                contentWidth: availableWidth

                                Column {
                                    width: sc20.availableWidth - 4
                                    topPadding: 10
                                    spacing: 14

                                    MpcGroupBox {
                                        width: parent.width
                                        title: qsTr("界面模式")

                                        OptRow {
                                            label: qsTr("窗口形态")
                                            OptCombo {
                                                Layout.fillWidth: true
                                                draft: panel.draftRef
                                                key: "uiMode"
                                                values: ["window", "embedded"]
                                                labels: [qsTr("传统窗口（多窗口）"),
                                                         qsTr("内嵌面板（浮动面板 + 侧板栏）")]
                                            }
                                        }
                                        Text {
                                            width: parent.width
                                            wrapMode: Text.WordWrap
                                            text: qsTr("内嵌模式把选项、菜单、关于等子窗口全部嵌入主窗口，并启用可停靠的侧板栏，适合 Android 等无窗口环境。无桌面窗口外壳时默认启用。")
                                            color: Mpc.textDim
                                            font.pixelSize: Mpc.fontSmallPx
                                        }
                                    }

                                    MpcGroupBox {
                                        width: parent.width
                                        title: qsTr("语言")

                                        OptRow {
                                            label: qsTr("界面语言")
                                            Text {
                                                text: qsTr("简体中文（跟随系统）")
                                                color: Mpc.text
                                                font.pixelSize: Mpc.fontPx
                                            }
                                        }
                                    }

                                    OptPlaceholder {
                                        text: qsTr("MPC-HC 的界面主题、语言切换、更新检查等选项尚未接入。")
                                    }
                                }
                            }
                        }

                        // ---------- 21 高级 ----------
                        Item {
                            ScrollView {
                                id: sc21
                                anchors.fill: parent
                                clip: true
                                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                                contentWidth: availableWidth

                                Column {
                                    width: sc21.availableWidth - 4
                                    topPadding: 10
                                    spacing: 14

                                    MpcGroupBox {
                                        width: parent.width
                                        title: qsTr("当前生效的渲染选项")

                                        Repeater {
                                            model: [
                                                { k: "scale", v: draft.scale },
                                                { k: "dscale", v: draft.dscale },
                                                { k: "cscale", v: draft.cscale },
                                                { k: "tone-mapping", v: draft.toneMapping },
                                                { k: "dither", v: draft.dither },
                                                { k: "deband", v: draft.deband ? "yes" : "no" },
                                                { k: "interpolation", v: draft.interpolation ? "yes" : "no" },
                                                { k: "deinterlace", v: draft.deinterlace ? "auto" : "no" },
                                                { k: "glsl-shaders", v: draft.shaders.length > 0 ? draft.shaders : "—" }
                                            ]
                                            delegate: OptRow {
                                                required property var modelData
                                                label: modelData.k
                                                Text {
                                                    Layout.fillWidth: true
                                                    text: modelData.v
                                                    color: Mpc.text
                                                    font.pixelSize: Mpc.fontPx
                                                    elide: Text.ElideRight
                                                }
                                            }
                                        }
                                    }

                                    MpcGroupBox {
                                        width: parent.width
                                        title: qsTr("构建信息")
                                        Text {
                                            width: parent.width
                                            wrapMode: Text.WordWrap
                                            text: "cpAnyPlayer " + Qt.application.version + " · " + app.backendName
                                            color: Mpc.text
                                            font.pixelSize: Mpc.fontPx
                                        }
                                    }

                                    OptPlaceholder {
                                        text: qsTr("MPC-HC 的任意高级选项编辑器（键值表 + 导入/导出）尚未实现，此处仅展示当前生效值。")
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        // 底部按钮
        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Text {
                Layout.fillWidth: true
                text: panel.dirty ? qsTr("设置已修改") : ""
                color: Mpc.textDim
                font.pixelSize: Mpc.fontSmallPx
            }

            MpcButton {
                text: qsTr("确定")
                implicitWidth: 88
                onClicked: {
                    panel.applyDraft()
                    panel.closeRequested()
                }
            }
            MpcButton {
                text: qsTr("取消")
                implicitWidth: 88
                onClicked: {
                    panel.loadDraft()
                    panel.closeRequested()
                }
            }
            MpcButton {
                text: qsTr("应用")
                implicitWidth: 88
                enabled: panel.dirty
                onClicked: panel.applyDraft()
            }
        }
    }

    Component.onCompleted: loadDraft()
}
