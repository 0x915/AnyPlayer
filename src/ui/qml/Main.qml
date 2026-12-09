import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import Cpap 1.0
import "components"
import "dialogs"
import "views"
import "theme/MpcTheme.js" as Mpc
import "theme/UiGeometry.js" as UiGeometry

ApplicationWindow {
    id: window

    visible: true
    width: 1200
    height: 720
    minimumWidth: (app.windowChromeAvailable && !app.embeddedUi) ? 640 : 0
    minimumHeight: (app.windowChromeAvailable && !app.embeddedUi) ? 400 : 0
    color: "transparent"    // 圆角外侧由 QML 背景留空 → 真透明（能透出桌面）
    flags: app.windowChromeAvailable ? (Qt.Window | Qt.FramelessWindowHint) : Qt.Window
    title: ((app.player.hasMedia && app.player.title.length > 0
             && window.settingBool("ui/titleBarFileName", true))
            ? (app.player.title + " - cpAnyPlayer") : "cpAnyPlayer")
           + (app.remoteControlled ? qsTr(" · 远程控制中") : "")

    property bool maximized: false
    property rect normalGeometry: Qt.rect(0, 0, 1200, 720)
    // 内嵌 UI 模式（Android 默认）：子窗口全部嵌入主窗口，变成浮动面板 + 侧板栏。
    readonly property bool embedded: app.embeddedUi
    /// 侧板栏页签（只有一条侧板栏；停靠在哪一侧由设置 ui/dockSide 决定）
    property int dockTabIndex: 0
    readonly property var dockTabs: [qsTr("文件管理器"), qsTr("播放列表"), qsTr("信息"), qsTr("字幕")]

    // ---------- UI 布局模式（手动切换，用于测试） ----------
    // 自动切换（按窗口短边/宽度判定桌面/平板/手机）已移除，规则待补；
    // 现在由设置 → 界面 → UI 布局 显式选择，三个形态的差异只体现在：
    //   · 侧板栏是否可用（phone 无侧板栏）
    //   · 设置页呈现方式（fullscreen 单页 / docked 停靠 / floating 浮动）
    readonly property string uiLayout: {
        settingsRevision
        return app.settings.get("ui/layoutMode", "desktop")
    }
    readonly property bool phoneLayout: window.uiLayout === "phone"
    readonly property bool tabletLayout: window.uiLayout === "tablet"
    // 自绘标题栏 / 底部进度条+控制条占用的高度（用于停靠设置面板）
    readonly property int chromeTop: (app.windowChromeAvailable && !app.fullscreen) ? 36 : 0
    readonly property int bottomBars: 62
    readonly property string settingsPresentation: {
        if (window.phoneLayout) return "fullscreen"
        if (window.tabletLayout) return "docked"
        if (app.windowChromeAvailable && window.width >= 1000) return "floating"
        return "docked"
    }
    /// 设置变更后重新求值（settings.get 不是可绑定属性）
    property int settingsRevision: 0
    /// Component.onCompleted 之前 geom 还是占位值：这期间不要让面板几何同步/写窗口
    property bool geometryReady: false

    // 进度条帧预览的采样网格（设置 → 播放 → 进度条帧预览）
    readonly property string previewMode: {
        settingsRevision
        return app.settings.get("ui/previewMode", "time")
    }
    readonly property int previewStepMs: {
        settingsRevision
        return app.settings.get("ui/previewStepMs", 500)
    }
    readonly property int previewStepPx: {
        settingsRevision
        return app.settings.get("ui/previewStepPx", 10)
    }
    readonly property int previewStepFps: {
        settingsRevision
        return app.settings.get("ui/previewStepFps", 10)
    }
    /// 预览气泡的相对大小（0.5~1.5 倍，设置 → 播放 → 进度条帧预览）
    readonly property real previewScale: {
        settingsRevision
        // 注意：不能用 `get(key, 1.0)`——QML 会把字面量 1.0 传成 int，SettingsStore
        // 按 fallback 类型转换就会走 toInt()，把 "1.5" 读成 0。用字符串再 parseFloat。
        const v = parseFloat(app.settings.get("ui/previewScale", "1.0"))
        return Math.max(0.5, Math.min(1.5, isNaN(v) ? 1.0 : v))
    }

    function settingBool(key, fallback) {
        settingsRevision
        return app.settings.get(key, fallback)
    }
    function settingInt(key, fallback) {
        settingsRevision
        return app.settings.get(key, fallback)
    }

    // ---------- 缩放相关尺寸 ----------
    // 换算（存 = 逻辑值 × 生效缩放，取 = 存值 ÷ 生效缩放）封装在模板化的
    // UI 数值属性里（app.ui.*，见 src/app/ui_property.h），QML 只见逻辑像素；
    // 写入即落盘。不能缩放的配置项仍直接用 app.settings。
    readonly property real uiScale: app.ui.scale
    /// 读取一个「绑定到 100% 缩放标度」的尺寸
    function storedLength(key, fallbackLogical) {
        settingsRevision
        const item = window.panelLengthItem(key)
        return item ? item.value : fallbackLogical
    }
    function panelLengthItem(key) {
        if (key === "ui/sidePanelWidth") return app.ui.sidePanelWidth
        return null
    }
    /// 老配置里的尺寸是「当时的逻辑像素」，首次升级时按当前 DPR 换算一次；
    /// 之后再把分散的 windowX/Y/Width/Height 收进 Vec2 属性（ui/windowPos / ui/windowSize）。
    function migrateSizeUnits() {
        if (app.settings.get("ui/sizeUnit", 0) < 1) {
            const dpr = window.uiScale
            const keys = ["ui/windowWidth", "ui/windowHeight", "ui/windowX", "ui/windowY",
                          "ui/sidePanelWidth"]
            for (var i = 0; i < keys.length; ++i) {
                if (app.settings.contains(keys[i]))
                    app.settings.set(keys[i], Math.round(app.settings.get(keys[i], 0) * dpr))
            }
            app.settings.set("ui/sizeUnit", 1)
        }
        if (!app.ui.windowSize.present
                && (app.settings.contains("ui/windowWidth")
                    || app.settings.contains("ui/windowHeight"))) {
            app.ui.seedWindowSize(app.settings.get("ui/windowWidth", 1200),
                                  app.settings.get("ui/windowHeight", 720))
        }
        if (!app.ui.windowPosition.present
                && (app.settings.contains("ui/windowX") || app.settings.contains("ui/windowY"))) {
            app.ui.seedWindowPosition(app.settings.get("ui/windowX", 0),
                                      app.settings.get("ui/windowY", 0))
        }
    }
    /// 侧板栏宽度写回（UI 数值属性内部即改即写），同时更新几何模型里的期望宽度
    function savePanelWidth(value) {
        app.ui.sidePanelWidth.value = Math.round(value)
        window.rememberPanelWidths()
    }
    /// 老配置迁移：以前左右两条侧板栏各有开关与宽度，现在只有一条（`ui/dockSide`）。
    /// 只在 `ui/dockSide` 缺失时跑一次：原来独用左侧板栏 → 迁到左边并沿用它的宽度。
    function migrateDockSide() {
        if (app.settings.contains("ui/dockSide"))
            return
        const leftWasOn = app.settings.get("ui/leftPanel", false)
        const rightWasOn = app.settings.get("ui/sidePanel", true)
        if (leftWasOn && !rightWasOn) {
            app.dockSide = "left"
            const old = app.settings.get("ui/leftPanelWidth", 0)
            if (old > 0 && window.uiScale > 0)
                app.ui.sidePanelWidth.value = Math.round(old / window.uiScale)
        } else {
            app.dockSide = "right"
        }
    }
    readonly property bool windowResizable:
        app.windowChromeAvailable && !window.maximized && !app.fullscreen
    /// 无边框缩放手柄的厚度；视频输入作用域要让开同样的宽度，
    /// 否则边缘按下会被输入路由吞掉，手柄永远收不到事件。
    readonly property int resizeMargin: 6
    /// 主窗体边框：2 个物理像素（按缩放取整，高 DPI 下跟着变粗）
    readonly property real windowBorderWidth: app.ui.stroke(2)
    /// 边框颜色（最大化时系统边框已在，改用浅一档；侧板栏分割线/标题栏分割线都取这个）
    readonly property color windowBorderColor: window.maximized ? Mpc.borderLight : Mpc.border
    /// 全 UI 统一圆角：直角模式下所有组件一起变直角（app.ui.radius 直接返回 0）
    readonly property int windowRadius: app.ui.radius
    readonly property bool windowRounded: app.ui.rounded

    onWindowRadiusChanged: window.applyWindowShape()
    onWindowRoundedChanged: window.applyWindowShape()

    /// 按当前尺寸/半径把窗口裁成圆角（外侧真正透明）；全屏/最大化时为直角
    function applyWindowShape() {
        const rounded = window.windowRounded && !app.fullscreen && !window.maximized
        app.applyWindowShape(window, rounded, rounded ? window.windowRadius : 0)
    }

    // ---------- 窗口尺寸模式（显式定义） ----------
    // dynamic：App 有权主动改变主窗体尺寸（桌面窗口化、未最大化）——系统不会单方面固定它。
    // fixed  ：主窗体尺寸由系统界面合成器掌握（最大化 / 全屏 / Android 内嵌与分屏），
    //          App 无权自行增减；用户造成的尺寸变化也来自合成器。派生规则如下：
    //   · 「跟随视频比例缩放窗口」只有 dynamic 才可能；
    //   · 侧板栏「外扩而不压缩画面」只有 dynamic + 分屏才可能，其余情况必然让画面变小。
    readonly property string windowSizeMode:
        (app.windowChromeAvailable && !app.fullscreen && !app.embeddedUi && !window.maximized)
        ? "dynamic" : "fixed"
    readonly property bool dynamicWindow: windowSizeMode === "dynamic"

    // ---------- 侧板栏（单实例） ----------
    // 左右只是「停靠位置」：由设置 ui/dockSide 决定；没启用的那一侧完全不占位、不可见。
    readonly property bool dockOnLeft: app.dockSide === "left"
    // 侧板栏呈现：docked（分屏占位）/ overlay（悬浮在画面上，失焦自动隐藏）
    readonly property string sidePanelMode: {
        settingsRevision
        return app.settings.get("ui/sidePanelMode", "docked")
    }
    readonly property bool sidePanelOverlay: sidePanelMode === "overlay"
    /// 面板是否可见（等价于以前的 sidecarVisible）
    readonly property bool dockVisible: app.sidePanelVisible && !window.phoneLayout
                                        && (!app.fullscreen || window.sidePanelOverlay)
    /// 面板占用的宽度（用哪边就是哪边的已生效宽度；0 = 收起 / 悬浮不占位）。
    /// 换边过程中有一帧「新那一侧还是 0、旧那一侧还没收回」，这里回落到另一侧的宽度，
    /// 避免面板先缩到最小再弹回（那会让内容区多做一次无意义的布局/重绘）。
    readonly property int dockSpan: {
        const own = window.dockOnLeft ? window.geom.left : window.geom.right
        if (own > 0)
            return own
        return window.dockVisible ? Math.max(window.geom.left, window.geom.right) : 0
    }
    /// 面板期望宽度（存盘值，按当前停靠侧取；收起时也保留）
    readonly property int dockDesiredWidth: window.dockOnLeft ? window.geom.dockLeft
                                                              : window.geom.dockRight
    /// 悬浮模式的宽度：不超过期望宽度，且始终给画面留出 160
    readonly property int dockOverlayWidth:
        Math.max(160, Math.min(window.dockDesiredWidth, window.width - 160))
    /// 侧板栏上边界：标题栏归主窗体所有、横跨整窗，面板都在它下面
    readonly property int sidecarTop:
        (app.windowChromeAvailable && !app.fullscreen) ? window.chromeTop : 0

    /// 几何状态：**唯一状态源**（规则与自检见 scripts/ui-geometry-model.py 与
    /// theme/UiGeometry.js）。面板宽度、窗口尺寸全部由它推导，不再各自维护计数器。
    /// 初始值只是占位，Component.onCompleted → restoreWindowGeometry() 会用真实工作区重建。
    /// 只启用一条侧板栏：停靠的那一侧拿宽度，另一侧恒为 0。
    property var geom: UiGeometry.make({ x: 0, y: 0, width: 1920, height: 1080 },
                                       1200, 0,
                                       window.dockOnLeft ? app.ui.sidePanelWidth.value : 0,
                                       window.dockOnLeft ? 0 : app.ui.sidePanelWidth.value,
                                       false, false, 720)

    /// 窗口几何被其它途径（缩放手柄 / 最大化 / 外部移动）改动后同步进模型。
    function syncGeomFromWindow() {
        // 拖边/拖角期间几何由我们自己算，**不回读窗口**：逻辑↔物理像素取整（分数缩放下
        // 尤其明显）会让读回的 x/y/宽/高与我们刚写下的值差 1px，拿它当下一帧的原点，
        // 本该固定的那条边就会每帧来回挪一像素 —— 看起来就是高频抖动。
        if (window.resizing)
            return
        const g = window.geom
        if (g.x === window.x && g.y === window.y && g.w === window.width
                && g.h === window.height)
            return
        window.geom = UiGeometry.withWindow(g, window.x, window.y, window.width,
                                            window.height, app.workArea(window))
    }

    /// 把模型结果写回窗口（一次设置，布局只重排一次）。
    function applyGeom(g, persist) {
        // 先落地上一帧挂起的请求，避免它在本帧之后把新几何盖回旧值
        app.flushWindowGeometry(window)
        window.geom = g
        // 整体设置：分次写 x/width 会先平移再缩放，中间那一帧「本该固定的边」会跑掉
        if (window.x !== g.x || window.y !== g.y || window.width !== g.w
                || window.height !== g.h)
            app.setWindowGeometry(window, g.x, g.y, g.w, g.h)
        window.noteContentSettled()
        if (persist)
            window.saveWindowGeometry()
    }

    /// 面板只能「从画面里挖」的路径（窗口外侧贴边 / 固定窗口 / 初始化兜底）：
    /// 面板保持期望宽度，但至少给画面留 160；窗口比面板还窄时才继续压面板。
    function dockWithoutGrowing(g, on) {
        if (window.dockOnLeft) {
            g = UiGeometry.setLeftVisibleFixed(g, on)
            return on ? UiGeometry.resizeLeftFixed(g, g.left) : g
        }
        g = UiGeometry.setRightVisibleFixed(g, on)
        return on ? UiGeometry.resizeRightFixed(g, g.right) : g
    }

    /// 开关面板（同步应用：显隐与几何同一帧完成，避免一帧闪移）。
    /// 只有一条侧板栏：启用的那一侧占位，另一侧恒为 0。
    /// 窗口外侧已经贴住（或越过）工作区边界、根本长不出宽度时，退化成「从画面里挖」——
    /// 否则 geom 里那一侧仍然是 0、而面板又必须显示，就会被画在画面上面（看起来像浮动面板）。
    function syncPanelWindowWidth() {
        window.rememberPanelWidths()   // 期望宽度跟着停靠侧走（另一侧清零）
        var g = UiGeometry.withWork(window.geom, app.workArea(window))
        const dynamic = window.dynamicWindow
        const on = window.dockVisible && !window.sidePanelOverlay
        if (window.dockOnLeft) {
            g = dynamic ? UiGeometry.setLeftVisible(g, on)
                        : window.dockWithoutGrowing(g, on)
            if (on && g.left < g.dockLeft)
                g = window.dockWithoutGrowing(g, on)
            g = dynamic ? UiGeometry.setRightVisible(g, false)
                        : UiGeometry.setRightVisibleFixed(g, false)
        } else {
            g = dynamic ? UiGeometry.setRightVisible(g, on)
                        : window.dockWithoutGrowing(g, on)
            if (on && g.right < g.dockRight)
                g = window.dockWithoutGrowing(g, on)
            g = dynamic ? UiGeometry.setLeftVisible(g, false)
                        : UiGeometry.setLeftVisibleFixed(g, false)
        }
        window.applyGeom(g, true)
    }

    /// 中缝拖动：按当前停靠侧改对应那条边。返回实际生效宽度。
    function resizeDockTo(w) {
        var g = UiGeometry.withWork(window.geom, app.workArea(window))
        if (window.dockOnLeft)
            g = window.dynamicWindow ? UiGeometry.resizeLeftTo(g, Math.round(w))
                                     : UiGeometry.resizeLeftFixed(g, Math.round(w))
        else
            g = window.dynamicWindow ? UiGeometry.resizeRightTo(g, Math.round(w))
                                     : UiGeometry.resizeRightFixed(g, Math.round(w))
        window.applyGeom(g, false)
        return window.dockSpan
    }

    /// 保存期望宽度（收起时不清零，下次打开沿用）。
    function rememberPanelWidths() {
        const w = app.ui.sidePanelWidth.value
        window.geom = UiGeometry.withDocks(window.geom,
                                           window.dockOnLeft ? w : 0,
                                           window.dockOnLeft ? 0 : w)
    }

    /// 把侧板栏挪到另一侧（面板标签栏右端的快捷按钮；等价于设置 → 界面 → 侧板栏位置）。
    /// 真正的位移由 dockSideChanged 的同一条同步路径完成（窗口总宽不变、画面整列平移）。
    function toggleDockSide() {
        app.dockSide = window.dockOnLeft ? "right" : "left"
    }

    Connections {
        target: app
        function onSidePanelVisibleChanged() {
            if (window.geometryReady) window.syncPanelWindowWidth()
        }
        function onDockSideChanged() {
            // 换边：期望宽度搬到新那一侧，再按新那一侧展开/收起（同一帧内完成）
            if (window.geometryReady) window.syncPanelWindowWidth()
        }
        function onFullscreenChanged() {
            window.applyWindowShape()
            window.syncPanelWindowWidth()
        }
    }

    onSidePanelModeChanged: window.syncPanelWindowWidth()
    onUiLayoutChanged: window.syncPanelWindowWidth()
    onWindowSizeModeChanged: window.syncPanelWindowWidth()
    onMaximizedChanged: {
        window.syncPanelWindowWidth()
        window.applyWindowShape()
    }

    function toggleMaximize() {
        if (window.maximized) {
            window.maximized = false
            if (window.normalGeometry.width > 0) {
                app.setWindowGeometry(window, window.normalGeometry.x,
                                      window.normalGeometry.y,
                                      Math.max(window.minimumWidth,
                                               window.normalGeometry.width),
                                      window.normalGeometry.height)
                window.syncGeomFromWindow()
                window.syncPanelWindowWidth()
            }
        } else {
            // 记的是**主窗体**几何（不是视频列宽）：还原时必须一次给回同样的窗口尺寸，
            // 否则面板宽度会被当成视频列宽度重新加一遍，视频区直接被挤到下限。
            window.normalGeometry = Qt.rect(window.x, window.y,
                                            Math.max(1, window.width), window.height)
            const wa = app.workArea(window)
            if (wa.width > 0) {
                window.maximized = true
                app.setWindowGeometry(window, wa.x, wa.y, wa.width, wa.height)
                window.syncGeomFromWindow()
            }
        }
    }

    function restoreWindowGeometry() {
        const wa = app.workArea(window)
        // windowSize 存「视频列」宽度，windowPosition 存「视频列的屏幕左边缘」。
        const sizeProp = app.ui.windowSize
        const posProp = app.ui.windowPosition
        var vw = sizeProp.present ? Math.round(sizeProp.value.width) : 1200
        var vh = sizeProp.present ? Math.round(sizeProp.value.height) : 720
        if (wa.width > 0) {
            vw = Math.max(window.minimumWidth, Math.min(vw, wa.width))
            vh = Math.min(vh, wa.height)
        }
        const rememberPos = app.settings.get("ui/rememberWindowPos", true)
        const vx = (rememberPos && posProp.present) ? Math.round(posProp.value.x)
                                                    : wa.x + Math.max(0, (wa.width - vw) / 2)
        const vy = (rememberPos && posProp.present) ? Math.round(posProp.value.y)
                                                    : wa.y + Math.max(0, (wa.height - vh) / 2)
        const dockWidth = app.ui.sidePanelWidth.value
        const dockL = window.dockOnLeft ? dockWidth : 0
        const dockR = window.dockOnLeft ? 0 : dockWidth
        const leftOn = window.dockVisible && window.dockOnLeft && !window.sidePanelOverlay
        const rightOn = window.dockVisible && !window.dockOnLeft && !window.sidePanelOverlay
        // 初始状态一次性由模型构造（含面板宽度与工作区限制），只做一次布局。
        var g = UiGeometry.make(wa, vw, vx, dockL, dockR,
                                leftOn && window.dynamicWindow,
                                rightOn && window.dynamicWindow, vh)
        // 外侧贴住工作区、面板没能拿到宽度时同样退化成「从画面里挖」，避免启动后
        // 面板浮在画面上（与 syncPanelWindowWidth 的兜底一致）
        if (rightOn && g.right < g.dockRight)
            g = window.dockWithoutGrowing(g, true)
        if (leftOn && g.left < g.dockLeft)
            g = window.dockWithoutGrowing(g, true)
        window.applyGeom(g, false)
    }

    function saveWindowGeometry() {
        if (window.maximized || app.fullscreen) return
        const g = window.geom
        if (app.settings.get("ui/rememberWindowSize", true)) {
            app.ui.windowSize.value = Qt.size(Math.max(1, UiGeometry.video(g)), g.h)
        }
        if (app.settings.get("ui/rememberWindowPos", true)) {
            app.ui.windowPosition.value = Qt.point(UiGeometry.videoX(g), g.y)
        }
    }



    onClosing: saveWindowGeometry()

    // 侧板栏「外扩」/「压缩画面」由呈现方式与窗口尺寸模式共同决定：
    //   动态窗口 + 分屏 → 窗口变宽，内容区尺寸与位置完全不变；
    //   固定窗口 + 分屏 → 系统不给 App 改窗口，面板只能从内容区里挖，画面随之变小；
    //   悬浮          → 面板浮在画面之上，不占位（失焦自动隐藏）。
    // 面板宽度 / 可见 / 停靠侧见上方「侧板栏（单实例）」一节。
    /// 播放器内容区（标题栏 + 画面 + 进度条 + 工具栏）的宽度
    readonly property int playerContentWidth:
        Math.max(160, window.geom.w - window.geom.right - window.geom.left)

    // 调整窗口大小时锁定画面宽高比（设置 → 界面 → 窗口）
    // 只在动态窗口模式下成立：固定窗口模式下尺寸不由 App 决定，只能做画面内留黑边适配。
    readonly property bool keepAspectOnResize:
        window.dynamicWindow && settingBool("ui/keepAspectOnResize", false)
    readonly property real videoAspect: app.player.videoHeight > 0
                                        ? app.player.videoWidth / app.player.videoHeight : 0
    /// 客户区里「不属于画面」的高度（标题栏 + 进度条 + 工具栏）
    readonly property int videoChromeHeight:
        app.fullscreen ? 0 : (window.chromeTop + window.bottomBars)
    /// 画面内容区（扣掉侧板栏与窗口装饰）—— 等比修正唯一依据：
    /// 用「内容区」而不是「窗口尺寸」比较，侧板栏开关只是把空间在面板与画面之间
    /// 重新分配时不会被误判成窗口缩放，而内容区真的变了（被最小宽度/工作区余量夹住、
    /// 左侧板栏开关、分屏↔悬浮切换等）就会被立刻修正回来。
    readonly property int contentWidth:
        Math.max(1, window.width - window.geom.right - window.geom.left)
    readonly property int contentHeight:
        Math.max(1, window.height - window.videoChromeHeight)

    /// 把当前的等比缩放参数推给平台层（Windows 用 WM_SIZING 钩子实现）。
    function syncResizeAspectLock() {
        app.setResizeAspectLock(window, window.keepAspectOnResize && window.videoAspect > 0,
                                window.videoAspect, window.dockSpan,
                                window.videoChromeHeight)
    }
    onKeepAspectOnResizeChanged: {
        syncResizeAspectLock()
        // 打开「保持画面比例」的瞬间就修正一次，不必等用户去拖一次窗口
        window.applyAspectHeightForContentWidth(window.contentWidth)
        window.noteContentSettled()
    }
    onVideoAspectChanged: syncResizeAspectLock()
    // 延迟一拍：同步调用会在 dockSpan 自己的求值链里首次创建原生窗口并回写尺寸，
    // 从而在属性求值过程中再次触发该属性，Qt 会报 binding loop。
    onDockSpanChanged: Qt.callLater(window.syncResizeAspectLock)
    onVideoChromeHeightChanged: syncResizeAspectLock()

    // 平台无关的兜底：尺寸稳定后把「画面区」拉回视频宽高比。
    // 拖动过程中 Windows 上的 WM_SIZING 钩子会实时修正；这里负责两件事：
    //   1) 修正原生缩放循环最后写回的尺寸（QML 在拖动期间设的高度会被它覆盖）；
    //   2) 在没有该钩子的平台（Android / Linux）上同样成立。
    // 按内容区「哪个方向变了」决定跟谁：
    //   只有高度变了（上下边拖动）→ 宽度跟随高度；
    //   其余（左右边/角/程序性改变/侧板栏开关顺带改变了内容区）→ 高度跟随宽度。
    property bool aspectCorrecting: false
    /// 上一次「稳定下来」的内容区尺寸：只比内容区，侧板栏只重排布局时自然不触发修正
    property size lastSettledContentSize: Qt.size(0, 0)
    /// 中缝拖动期间：被移动的是中缝与它内侧的画面，窗口尺寸必须保持不变，
    /// 此时画面比例由黑边吸收，不做窗口等比修正。
    property bool seamAdjusting: false

    /// 记下当前内容区尺寸作为下一次比较的基准（不修改任何尺寸）
    function noteContentSettled() {
        window.lastSettledContentSize = Qt.size(window.contentWidth, window.contentHeight)
    }

    Timer {
        id: aspectSettleTimer
        interval: 140
        repeat: false
        onTriggered: {
            if (window.seamAdjusting)
                window.noteContentSettled()
            else {
                window.correctAspectRatio()
                window.noteContentSettled()
            }
        }
    }

    Timer {
        id: seamIdleTimer
        interval: 400
        repeat: false
        onTriggered: {
            window.seamAdjusting = false
            window.noteContentSettled()
        }
    }

    // 窗口尺寸一变就排一次修正：稳定后按内容区比较，判断该跟哪个方向。
    // 拖动中（resizing）不排：拖动本身每帧都在算几何，这里再来一次就是互相打架。
    onXChanged: window.syncGeomFromWindow()
    onYChanged: window.syncGeomFromWindow()
    onWidthChanged: {
        window.syncGeomFromWindow()
        if (!window.resizing)
            aspectSettleTimer.restart()
    }
    onHeightChanged: {
        window.syncGeomFromWindow()
        if (!window.resizing)
            aspectSettleTimer.restart()
    }

    /// 按「内容区宽度」直接给出应有的窗口高度（不读回窗口当前值，避开平台尚未落地的尺寸）。
    /// 保持比例关闭 / 尺寸不由 App 掌握时什么都不做。
    /// 注意：只有用户动作（勾选「保持画面比例」）会走这里 —— 侧板栏开关不允许改动高度。
    function applyAspectHeightForContentWidth(contentW) {
        if (!window.keepAspectOnResize || window.videoAspect <= 0 || contentW <= 0)
            return
        if (window.maximized || app.fullscreen || window.phoneLayout)
            return
        const h = Math.round(contentW / window.videoAspect) + window.videoChromeHeight
        if (h !== window.height)
            window.height = h
    }

    function correctAspectRatio() {
        if (!window.keepAspectOnResize || window.videoAspect <= 0)
            return
        // 拖边/拖角期间由 updateResize 自己算比例；这里再改一次会和拖动打架（窗口来回跳）
        if (window.maximized || app.fullscreen || window.phoneLayout
                || window.aspectCorrecting || window.resizing)
            return
        const ref = window.lastSettledContentSize
        if (ref.width <= 0 || ref.height <= 0)
            return
        const contentW = window.contentWidth
        const contentH = window.contentHeight
        const widthChanged = Math.abs(contentW - ref.width) > 1
        const heightChanged = Math.abs(contentH - ref.height) > 1
        if (!widthChanged && !heightChanged)
            return

        window.aspectCorrecting = true
        var newW = window.width
        var newH = window.height
        if (heightChanged && !widthChanged) {
            // 纵向变化：宽度跟随高度（右边伸展，左边与顶边不动）
            newW = Math.max(window.minimumWidth,
                            Math.round(contentH * window.videoAspect)
                            + window.geom.right + window.geom.left)
        } else {
            // 横向变化：高度跟随宽度（顶边不动）
            newH = Math.round(contentW / window.videoAspect) + window.videoChromeHeight
        }
        if (!window.phoneLayout)
            window.setWindowSize(newW, newH)
        window.aspectCorrecting = false
    }

    function setWindowSize(w, h) {
        if (w !== window.width || h !== window.height)
            app.setWindowGeometry(window, window.x, window.y, w, h)
    }

    // ---------- 无边框窗口缩放（自己算几何） ----------
    // 无边框 + WS_POPUP 的窗口在 Windows 上没有缩放边框，Qt 的 startSystemResize()
    // 进不了系统缩放循环（等于拖不动）；直接用指针位移改窗口几何，各平台一致，
    // 也让「保持画面比例」不依赖 WM_SIZING 这类平台钩子。
    property int resizeEdges: 0
    property bool resizing: false
    property rect resizeStartRect: Qt.rect(0, 0, 0, 0)
    /// 本次拖动算出的矩形（当前请求值）：只用来同步布局与提交，
    /// **不作为下一次计算的基准**（那会把「已请求还没落地」的值带回给指针坐标）。
    property rect resizeRect: Qt.rect(0, 0, 0, 0)
    /// 按下时的指针**屏幕**坐标（逻辑像素，= 当时生效的窗口原点 + 窗口内坐标）。
    /// 拖动位移一律用屏幕坐标算，绝不能用窗口内坐标去对「固定边」求差：
    ///   · `centroid.scenePosition` 是相对**已经落地**的窗口原点的；
    ///   · 窗口几何在本帧里是「已请求、等 afterAnimating 才落地」的（requestWindowGeometry）。
    /// 拿本帧已请求的宽度当锚点（旧实现读 `resizeRect.width`），同一帧内两套坐标差一个
    /// 请求量 —— 而拖左边/上边时窗口原点正好在这一帧里移动，误差就等于「这一帧的指针位移」，
    /// 事件越多、拖得越快抖得越夸张；拖右边/下边时锚点恒为 0，所以从来没抖过。
    /// 屏幕坐标 = `window.x/y`（生效值）+ `scenePos`（相对同一个生效值），两者的时间基准一致，
    /// 于是「已请求还没落地」的那一帧也不会被带偏。
    property point resizePressGlobal: Qt.point(0, 0)
    /// 生效缩放（逻辑↔物理的换算因子，与 Qt 的 `toNativePixels` 用的是同一个）
    readonly property real resizeScale: window.uiScale > 0 ? window.uiScale : 1
    /// 按下时四条边各自的**物理**坐标（整数）。拖动中被固定的那两条边的物理坐标必须
    /// 逐帧保持这个值 —— 逻辑像素只是「1/scale 网格」，光靠 round 逻辑边保不住物理边。
    property int resizeNativeLeft: -1
    property int resizeNativeTop: -1
    property int resizeNativeRight: -1
    property int resizeNativeBottom: -1

    /// 物理值 `n` 能否由某个整数逻辑值精确命中（Qt 按 `qRound(逻辑 × 生效缩放)` 换算，
    /// 分数缩放下并非每个整数都取得到：150% 时 ≡1 (mod 3) 的那些会被跳过）。
    /// 命中返回该逻辑值，否则返回 -1。
    function logicalHittingNative(n) {
        const s = window.resizeScale
        const k = Math.round(n / s)
        if (Math.round(k * s) === n)
            return k
        if (Math.round((k + 1) * s) === n)
            return k + 1
        if (Math.round((k - 1) * s) === n)
            return k - 1
        return -1
    }

    /// 把「被拖动的那条边」放到整数物理像素上，同时保证尺寸也能被整数逻辑值命中，
    /// 于是**固定边**的物理位置逐帧恒定。返回 { moving, size }（逻辑值）；
    /// 移动边最多少走 3 个物理像素（藏在指针底下，肉眼不可见）。
    function snapAxis(movingNative, pinnedNative, movingIsStart) {
        for (var d = 0; d <= 3; ++d) {
            const cands = (d === 0) ? [movingNative] : [movingNative - d, movingNative + d]
            for (var i = 0; i < cands.length; ++i) {
                const mn = cands[i]
                const sizeN = movingIsStart ? (pinnedNative - mn) : (mn - pinnedNative)
                if (sizeN < 1)
                    continue
                const moving = window.logicalHittingNative(mn)
                const size = window.logicalHittingNative(sizeN)
                if (moving >= 0 && size >= 0)
                    return { moving: moving, size: size }
            }
        }
        return null
    }

    function beginResize(edges, scenePos) {
        if (!window.windowResizable)
            return
        window.resizeEdges = edges
        window.resizeStartRect = Qt.rect(window.x, window.y, window.width, window.height)
        window.resizeRect = window.resizeStartRect
        window.resizePressGlobal = Qt.point(window.x + scenePos.x, window.y + scenePos.y)
        const s = window.resizeScale
        window.resizeNativeLeft = Math.round(window.x * s)
        window.resizeNativeTop = Math.round(window.y * s)
        window.resizeNativeRight = window.resizeNativeLeft + Math.round(window.width * s)
        window.resizeNativeBottom = window.resizeNativeTop + Math.round(window.height * s)
        // 缩放期间不做等比兜底：那是给系统缩放循环写的防抖，这里每帧都在算几何
        aspectSettleTimer.stop()
        window.resizing = true
    }

    /// 调整主窗体大小（拖的是主窗体的边/角，与侧板栏无关：侧板栏只是主窗体内部的
    /// 三段式布局，主窗体怎么变，内部按比例重排）。
    /// 算法对齐 MPC-HC 的 CMainFrame::OnSizing（模型与自检见 scripts/ui-resize-model.py）：
    ///   · 只移动**被拖动的那条边**，对侧边（固定边）永远不动，最小尺寸也只回推被拖动边；
    ///   · 拖左右边由宽度定高度，拖上下边由高度定宽度，拖角按宽度定高度；
    ///   · 等比时被拖动边落到指针位置，另一维度伸展、其外侧边保持不动。
    /// 「画面」= 客户区减掉侧板栏宽度与标题栏/进度条/工具栏高度。
    ///
    /// 位移的原点是**按下时的屏幕坐标**：整段计算 = 按下时的窗口矩形 + 指针的屏幕位移，
    /// 是个纯函数（不回读拖动中的窗口宽高、也不读本帧还没落地的请求值），
    /// 所以无论一帧里有多少个指针事件、窗口有没有跟上，结果都一样 —— 不会自我激励。
    function updateResize(scenePos) {
        if (!window.resizing)
            return
        const edges = window.resizeEdges
        const s = window.resizeStartRect
        // 屏幕位移 = (生效窗口原点 + 窗口内坐标) − 按下时的屏幕坐标
        const dx = (window.x + scenePos.x) - window.resizePressGlobal.x
        const dy = (window.y + scenePos.y) - window.resizePressGlobal.y

        var left = s.x
        var top = s.y
        var right = s.x + s.width
        var bottom = s.y + s.height
        if (edges & Qt.LeftEdge) left = s.x + dx
        if (edges & Qt.RightEdge) right = s.x + s.width + dx
        if (edges & Qt.TopEdge) top = s.y + dy
        if (edges & Qt.BottomEdge) bottom = s.y + s.height + dy

        // 最小尺寸：把「被拖动的那条边」推回去，对侧边不动
        if (right - left < window.minimumWidth) {
            if (edges & Qt.LeftEdge) left = right - window.minimumWidth
            else right = left + window.minimumWidth
        }
        if (bottom - top < window.minimumHeight) {
            if (edges & Qt.TopEdge) top = bottom - window.minimumHeight
            else bottom = top + window.minimumHeight
        }

        if (window.keepAspectOnResize && window.videoAspect > 0) {
            const extraW = window.geom.right + window.geom.left
            const extraH = window.videoChromeHeight
            const horizontal = (edges & (Qt.LeftEdge | Qt.RightEdge)) !== 0
            const vertical = (edges & (Qt.TopEdge | Qt.BottomEdge)) !== 0
            if (horizontal || !vertical) {
                const videoW = Math.max(1, (right - left) - extraW)
                const h = Math.round(videoW / window.videoAspect) + extraH
                if (edges & Qt.TopEdge) top = bottom - h
                else bottom = top + h
            } else {
                const videoH = Math.max(1, (bottom - top) - extraH)
                const w = Math.round(videoH * window.videoAspect) + extraW
                if (edges & Qt.LeftEdge) left = right - w
                else right = left + w
            }
            // 等比后仍要满足最小尺寸（最小尺寸优先，比例由视频黑边吸收）
            if (right - left < window.minimumWidth) {
                if (edges & Qt.LeftEdge) left = right - window.minimumWidth
                else right = left + window.minimumWidth
            }
            if (bottom - top < window.minimumHeight) {
                if (edges & Qt.TopEdge) top = bottom - window.minimumHeight
                else bottom = top + window.minimumHeight
            }
        }

        // 取整到整数边（先定两条边再算宽高）
        var l = Math.round(left)
        var t = Math.round(top)
        var r = Math.round(right)
        var b = Math.round(bottom)
        // 分数缩放下（125% / 150%）光把逻辑边取整不够：平台按 qRound(逻辑 × 缩放) 换算
        // 位置与尺寸，1150 → 1725、1161 → 1742 这种跳法会让「本该固定」的那条边每帧在
        // 两个物理像素之间来回（实测 1874 / 1875 / 1876 交替）。
        // 这里改成：**固定边**直接钉在按下时的物理坐标上，被拖动的那条边在指针附近找
        // 「位置与尺寸都能精确命中整数物理像素」的逻辑值 —— 固定边因此逐帧恒定。
        const scale = window.resizeScale
        if (scale > 1.001) {
            if (edges & Qt.LeftEdge) {
                const hit = window.snapAxis(Math.round(left * scale),
                                            window.resizeNativeRight, true)
                if (hit) { l = hit.moving; r = l + hit.size }
            } else if (edges & Qt.RightEdge) {
                const hit = window.snapAxis(Math.round(right * scale),
                                            window.resizeNativeLeft, false)
                if (hit) r = l + hit.size
            }
            if (edges & Qt.TopEdge) {
                const hit = window.snapAxis(Math.round(top * scale),
                                            window.resizeNativeBottom, true)
                if (hit) { t = hit.moving; b = t + hit.size }
            } else if (edges & Qt.BottomEdge) {
                const hit = window.snapAxis(Math.round(bottom * scale),
                                            window.resizeNativeTop, false)
                if (hit) b = t + hit.size
            }
            // 吸附后仍要满足最小尺寸：只回推被拖动的那条边，固定边保持不动
            if ((edges & Qt.LeftEdge) && r - l < window.minimumWidth)
                l = r - window.minimumWidth
            if ((edges & Qt.RightEdge) && r - l < window.minimumWidth)
                r = l + window.minimumWidth
            if ((edges & Qt.TopEdge) && b - t < window.minimumHeight)
                t = b - window.minimumHeight
            if ((edges & Qt.BottomEdge) && b - t < window.minimumHeight)
                b = t + window.minimumHeight
        }
        window.aspectCorrecting = true
        window.resizeRect = Qt.rect(l, t, Math.max(1, r - l), Math.max(1, b - t))
        // 几何模型同步到拖动结果：布局（画面列、侧板栏、控制条）据此在本帧内重排，
        // 否则拖动期间 geom 还是旧值，画面区要等松手才跳到新尺寸。
        window.geom = UiGeometry.withWindow(window.geom, window.resizeRect.x,
                                            window.resizeRect.y, window.resizeRect.width,
                                            window.resizeRect.height, window.geom.work)
        // 帧内合并 + 渲染前提交：窗口位置尺寸与本帧重排后的内容同一次合成生效。
        app.requestWindowGeometry(window, window.resizeRect.x, window.resizeRect.y,
                                  window.resizeRect.width, window.resizeRect.height)
        window.aspectCorrecting = false
    }

    function endResize() {
        if (!window.resizing)
            return
        window.resizing = false
        // 收尾：把这一帧挂起的几何立刻落地，再同步一次真实几何（分数 DPI 可能取整掉几像素）。
        // 这里不做等比修正 —— 拖动每帧已经算过，松手再改一次会看到「松手跳一下」。
        app.flushWindowGeometry(window)
        window.syncGeomFromWindow()
        window.noteContentSettled()
        // 即改即写：拖完立刻落盘，崩溃也不丢
        window.saveWindowGeometry()
    }

    // ---------- 视频手势：拖动跳转 / 长按倍速 ----------
    // 触屏与鼠标共用一套阈值，目的是「不抽搐、不误判」：
    //   · 拖动死区 6 逻辑像素；
    //   · 位置变化 < 120px 且距上次跳转 < 120ms 的连续事件直接丢弃（节流）；
    //   · 双击窗口 320ms、长按 550ms。
    readonly property int doubleTapMs: 320
    readonly property int longPressMs: 550
    property bool seeking: false
    property real seekPressX: 0
    property double seekStartMs: 0
    property double seekLastMs: -1
    property double seekLastStamp: 0
    readonly property real seekDeadZone: 6
    property bool speedBoosting: false
    property double speedBeforeBoost: 1

    function beginSeek(localX) {
        if (!app.player.hasMedia || app.player.durationMs <= 0)
            return
        window.seeking = true
        window.seekPressX = localX
        window.seekStartMs = app.player.positionMs
        window.seekLastMs = -1
        window.seekLastStamp = 0
    }

    function updateSeek(localX) {
        if (!window.seeking)
            return
        const dx = localX - window.seekPressX
        if (Math.abs(dx) < window.seekDeadZone)
            return
        const duration = app.player.durationMs
        if (duration <= 0)
            return
        const span = Math.max(1, videoArea.width)
        const target = Math.max(0, Math.min(duration, window.seekStartMs + dx / span * duration))
        const now = Date.now()
        if (window.seekLastMs >= 0 && Math.abs(target - window.seekLastMs) < 120
                && now - window.seekLastStamp < 120)
            return
        window.seekLastMs = target
        window.seekLastStamp = now
        app.player.seekTo(Math.round(target))
    }

    function endSeek() {
        window.seeking = false
    }

    function beginSpeedBoost() {
        if (!app.player.hasMedia || window.speedBoosting || window.seeking)
            return
        window.speedBeforeBoost = app.player.speed > 0 ? app.player.speed : 1
        window.speedBoosting = true
        app.player.setSpeed(window.speedBeforeBoost * 2)
        app.showToast(qsTr("2× 倍速播放"))
    }

    function endSpeedBoost() {
        if (!window.speedBoosting)
            return
        window.speedBoosting = false
        app.player.setSpeed(window.speedBeforeBoost)
    }

    // ---------- 视图切换（单窗口内的「标签页」） ----------
    // 播放器 / 设置 / 文件 三个视图共用一个主窗口：不再创建任何子窗口。
    property string currentView: "player"

    function setView(name) {
        if (name === window.currentView)
            return
        window.currentView = name
        app.setDialogOpen(name !== "player")
        // 悬浮侧板栏只在播放视图里存在，切走就收起
        if (window.sidePanelOverlay)
            app.sidePanelVisible = false
        if (name === "settings")
            optionsInline.openAt(0)
        // 从设置/文件返回播放器时补一次重绘，避免视频层停在旧内容上
        if (name === "player")
            window.requestUpdate()
    }

    function requestUpdate() {
        if (nativeVideo)
            nativeVideo.requestRepaint()
    }

    // ---------- 布局 ----------
    // 三段式：左侧板栏（预留） | 播放器内容（标题栏 + 视图） | 右侧板栏
    // 中间这一列才是"播放窗口组件"，两个侧板栏是主窗体的一部分（Android 尤其重要：
    // 没有系统窗口，只有一个屏幕区域，所有内容必须在同一个窗口里排布）。
    // ---------- 主窗体结构 ----------
    // 标题栏与窗口边框归主窗体所有，横跨整窗；三段式内容区在它下面。
    // 播放窗口组件退化为「视频输出 + 底部控制条」，不再自带标题栏。

    /// 窗口背景：整块圆角矩形（圆角外侧不绘制任何东西 → 桌面透出）。
    /// 边框另外叠在最上层（见「窗口边框」），两者用同一个半径，弧线严格重合。
    Rectangle {
        id: windowBackdrop
        anchors.fill: parent
        color: Mpc.bg
        radius: window.maximized ? 0 : window.windowRadius
        antialiasing: true
    }

    ColumnLayout {
        id: rootColumn
        anchors.fill: parent
        spacing: 0

        // 自绘标题栏（无系统窗口外壳）
        Rectangle {
            id: titleBar
            Layout.fillWidth: true
            Layout.preferredHeight: 36
            visible: !app.fullscreen && app.windowChromeAvailable
            color: Mpc.face
            // 顶部两角跟着主窗体圆角走（否则标题栏的直角会盖住圆角）
            readonly property int cornerRadius: window.maximized ? 0 : window.windowRadius
            topLeftRadius: cornerRadius
            topRightRadius: cornerRadius
            antialiasing: true

            MouseArea {
                id: titleDragArea
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton

                property point pressPos

                onPressed: function (mouse) { pressPos = Qt.point(mouse.x, mouse.y) }
                onPositionChanged: {
                    if (!pressed || window.maximized) return
                    if (Math.abs(mouse.x - pressPos.x) > 4
                            || Math.abs(mouse.y - pressPos.y) > 4) {
                        window.startSystemMove()
                    }
                }
                onDoubleClicked: window.toggleMaximize()
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                // 右侧给窗口按钮留位（3 × 46px），否则视图标签会被压到按钮下面
                anchors.rightMargin: app.windowChromeAvailable ? 3 * 46 : 0
                spacing: 8

                Image {
                    source: "qrc:/app.png"
                    sourceSize.width: 18
                    sourceSize.height: 18
                    width: 18
                    height: 18
                }
                // 标题栏左边只显示当前文件名（不再显示软件名）
                Text {
                    Layout.fillWidth: true
                    text: app.player.hasMedia && app.player.title.length > 0
                          ? app.player.title : qsTr("未打开文件")
                    color: Mpc.text
                    font.pixelSize: 12
                    elide: Text.ElideRight
                }

                Rectangle {
                    visible: app.remoteControlled
                    Layout.preferredWidth: titleRemote.implicitWidth + 12
                    Layout.preferredHeight: 18
                    radius: app.ui.radius
                    color: Mpc.lin("#33FF6B6B")
                    Text {
                        id: titleRemote
                        anchors.centerIn: parent
                        text: "REMOTE"
                        color: Mpc.lin("#FF8A8A")
                        font.pixelSize: 10
                        font.bold: true
                    }
                }

                // 视图切换（播放器 / 设置 / 文件）：放在窗口按钮左侧
                Row {
                    Layout.alignment: Qt.AlignVCenter
                    spacing: 2

                    Repeater {
                        model: [
                            { id: "player", label: qsTr("播放器") },
                            { id: "settings", label: qsTr("设置") },
                            { id: "files", label: qsTr("文件") }
                        ]
                        delegate: Rectangle {
                            required property var modelData
                            height: 26
                            width: viewTabText.implicitWidth + 20
                            radius: app.ui.radius
                            color: window.currentView === modelData.id
                                   ? Mpc.accent
                                   : (tabHover.containsMouse ? Mpc.faceHover : "transparent")
                            anchors.verticalCenter: parent.verticalCenter

                            Text {
                                id: viewTabText
                                anchors.centerIn: parent
                                text: modelData.label
                                color: window.currentView === modelData.id
                                       ? Mpc.lin("#08131F") : Mpc.text
                                font.pixelSize: 12
                            }
                            MouseArea {
                                id: tabHover
                                anchors.fill: parent
                                hoverEnabled: true
                                onClicked: window.setView(modelData.id)
                            }
                        }
                    }
                }
            }

            Row {
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                z: 3

                WindowControl {
                    glyph: "\u2014"
                    onClicked: window.showMinimized()
                }
                WindowControl {
                    glyph: window.maximized ? "\u2750" : "\u25A1"
                    onClicked: window.toggleMaximize()
                }
                WindowControl {
                    glyph: "\u2715"
                    danger: true
                    onClicked: window.close()
                }
            }

            // 标题栏输入槽（当前由 DragHandler/MouseArea 处理，保留给未来绑定）
            InputScope {
                anchors.fill: parent
                scopeId: "titlebar"
                capturesPointer: false
            }

            // 标题栏底部与内容区之间的分割线：颜色/宽度与主窗体边框一致
            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: window.windowBorderWidth
                color: window.windowBorderColor
            }
        }

        // 内容区：侧板栏占位 | 播放组件（视频 + 控制条） | 侧板栏占位
        // 面板本体是浮在窗口上的单实例（见下方「侧板栏（单实例）」），这里只留两队占位。
        RowLayout {
            id: shellRow
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

        // 停靠在左侧时给面板留出的位置（0 = 不占位）
        Item {
            Layout.preferredWidth: window.dockOnLeft ? window.dockSpan : 0
            Layout.fillHeight: true
        }

        ColumnLayout {
            id: playerColumn
            Layout.fillHeight: true
            Layout.preferredWidth: window.playerContentWidth
            Layout.fillWidth: true
            spacing: 0

        RowLayout {
            id: playerArea
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0
            visible: window.currentView === "player"

            // 视频区域（原生视频窗口由 VideoSurface 创建）
            Item {
                id: videoArea
                Layout.fillWidth: true
                Layout.fillHeight: true

                Rectangle {
                    anchors.fill: parent
                    color: Mpc.videoBg
                }

                VideoSurface {
                    anchors.fill: parent
                }

                // 视频手势层（触屏与鼠标行为完全一致）：
                //   双击 → 播放/暂停；按住左右拖动 → 拖动跳转；长按 → 临时倍速
                // 用 MouseArea 而不是 QML 手势处理器：触屏会被 Qt 合成为鼠标事件，
                // 一条路径即可覆盖两者，也便于自己做防抖（阈值 + 节流）。
                MouseArea {
                    id: gestureArea
                    anchors.fill: parent
                    anchors.margins: window.windowResizable ? window.resizeMargin : 0
                    acceptedButtons: Qt.LeftButton
                    hoverEnabled: false

                    property real pressX: 0
                    property bool dragged: false
                    property bool boosting: false
                    property bool suppressed: false
                    property double lastTapMs: 0

                    Timer {
                        id: longPressTimer
                        interval: window.longPressMs
                        repeat: false
                        onTriggered: {
                            if (!gestureArea.pressed || gestureArea.dragged)
                                return
                            gestureArea.boosting = true
                            window.beginSpeedBoost()
                        }
                    }

                    onPressed: function (mouse) {
                        gestureArea.pressX = mouse.x
                        gestureArea.dragged = false
                        gestureArea.boosting = false
                        gestureArea.suppressed = false
                        const now = Date.now()
                        if (now - gestureArea.lastTapMs < window.doubleTapMs) {
                            // 双击：播放/暂停；本次按下不再参与长按或拖动
                            gestureArea.lastTapMs = 0
                            gestureArea.suppressed = true
                            longPressTimer.stop()
                            app.player.togglePause()
                            return
                        }
                        gestureArea.lastTapMs = now
                        longPressTimer.restart()
                    }

                    onPositionChanged: function (mouse) {
                        if (!pressed || gestureArea.suppressed)
                            return
                        if (!gestureArea.dragged
                                && Math.abs(mouse.x - gestureArea.pressX) > window.seekDeadZone) {
                            gestureArea.dragged = true
                            longPressTimer.stop()
                            if (gestureArea.boosting) {
                                // 长按之后又拖：先结束倍速，本次不跳转（避免一次操作两个动作）
                                gestureArea.boosting = false
                                gestureArea.suppressed = true
                                window.endSpeedBoost()
                                return
                            }
                            window.beginSeek(mouse.x)
                        }
                        if (gestureArea.dragged)
                            window.updateSeek(mouse.x)
                    }

                    function settle() {
                        longPressTimer.stop()
                        if (gestureArea.dragged)
                            window.endSeek()
                        if (gestureArea.boosting) {
                            gestureArea.boosting = false
                            window.endSpeedBoost()
                        }
                        gestureArea.dragged = false
                    }

                    onReleased: gestureArea.settle()
                    onCanceled: gestureArea.settle()
                }

                // 视频区域：组件级输入作用域（默认不向父级冒泡）
                InputScope {
                    // 让开窗口边缘的缩放手柄：输入路由会先吞掉作用域内的按下，
                    // 不留出这条边，无边框窗口的边缘就完全拖不动。
                    anchors.fill: parent
                    anchors.margins: window.windowResizable ? window.resizeMargin : 0
                    scopeId: "video"
                    capturesPointer: app.player.hasMedia
                                     && !app.contextMenuOpen
                                     && !app.dialogOpen
                    // 只接管右键与滚轮；单击/双击/长按/拖动都交给上面的 QML 手势层
                    captureTriggers: ["Secondary", "WheelUp", "WheelDown"]
                    capturesKeys: false
                    propagateUnhandled: false
                    bindings: [
                        { trigger: "Secondary",  action: "Ui.ContextMenu" },
                        { trigger: "WheelUp",    action: "Playback.VolumeUp" },
                        { trigger: "WheelDown",  action: "Playback.VolumeDown" }
                    ]
                    onTriggered: function (action, trigger, pos) {
                        app.triggerAction(action, pos)
                    }
                }

                // 无媒体时的提示（原生窗口此时隐藏）
                Column {
                    visible: !app.player.hasMedia
                    anchors.centerIn: parent
                    spacing: 12

                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: "cpAnyPlayer"
                        color: Mpc.lin("#D8D8D8")
                        font.pixelSize: 32
                        font.bold: true
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: app.windowChromeAvailable
                              ? qsTr("将文件拖放到此处，或点击打开文件")
                              : qsTr("点击下方按钮打开文件")
                        color: Mpc.textDim
                        font.pixelSize: Mpc.fontPx
                    }
                    MpcButton {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: qsTr("打开文件…")
                        onClicked: app.requestOpenFile()
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        visible: app.windowChromeAvailable
                        text: qsTr("右键查看更多命令")
                        color: Mpc.lin("#6E6E6E")
                        font.pixelSize: Mpc.fontSmallPx
                    }
                }

                MpcContextMenu {
                    id: contextMenu
                }

                DropArea {
                    anchors.fill: parent
                    onDropped: function (drop) {
                        if (drop.hasUrls && drop.urls.length > 0)
                            app.openUrl(drop.urls[0])
                    }
                }
            }
        }


        // 细进度条
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 18
            color: Mpc.face
            // 抬高绘制层级：预览气泡溢出到下方工具栏时也能显示
            z: 2
            visible: (app.fullscreen ? app.controlsVisible : true)
                     && window.currentView === "player"

            MpcSeekBar {
                id: seekBar
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 8
                previewMode: window.previewMode
                previewStepMs: window.previewStepMs
                previewStepPx: window.previewStepPx
                previewStepFps: window.previewStepFps
                previewPixelHeight: window.previewPixelHeight
            }

            // 进度条输入槽（滑块自身处理；未来可在这里绑定滚轮/右键）
            InputScope {
                anchors.fill: parent
                scopeId: "seekbar"
                capturesPointer: false
            }
        }

        // 工具栏
        MpcControlBar {
            id: controlBar
            Layout.fillWidth: true
            Layout.preferredHeight: 44
            visible: (app.fullscreen ? app.controlsVisible : true)
                     && window.currentView === "player"
        }

        // ---------- 设置视图（原独立选项窗口 → 主窗口内的标签页） ----------
        Item {
            id: settingsView
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: window.currentView === "settings"

            OptionsPanel {
                id: optionsInline
                anchors.fill: parent
                windowSizeMode: window.windowSizeMode
                uiLayout: window.uiLayout
                onCloseRequested: window.setView("player")
                onApplied: app.showToast(qsTr("设置已应用"))
            }
        }

        // ---------- 文件管理器视图 ----------
        Item {
            id: filesView
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: window.currentView === "files"

            FileManagerView {
                id: fileManager
                anchors.fill: parent
                onFileActivated: function (path) {
                    app.openUrl(app.pathToUrl(path))
                    window.setView("player")
                }
            }
        }
        }   // playerColumn（视频输出 + 底部控制条；标题栏已归主窗体）

        // 侧板栏占位：停靠在右侧时给面板留出的位置（0 = 不占位）
        Item {
            Layout.preferredWidth: window.dockOnLeft ? 0 : window.dockSpan
            Layout.fillHeight: true
        }
    }   // shellRow
    }   // rootColumn

    // ---------- 侧板栏（单实例） ----------
    // 只有一条面板：停靠在哪一侧由设置 ui/dockSide 决定（另一侧完全不占位）。
    // 分屏：贴住窗口的停靠侧。动态窗口下这块宽度由窗口外扩补偿，画面尺寸与位置不变；
    //        固定窗口下系统不给 App 改窗口，面板只能从内容区里挖，画面随之变小。
    // 悬浮：浮在画面之上，点面板以外的地方即收起（相当于失焦自动隐藏）。
    SidePanel {
        id: sidePanel
        x: window.dockOnLeft ? 0 : window.width - width
        // 标题栏由主窗体持有，面板从标题栏下方开始
        y: window.sidecarTop
        width: window.dockSpan > 0 ? window.dockSpan : window.dockOverlayWidth
        height: window.height - window.sidecarTop
        visible: window.dockVisible
        z: window.sidePanelOverlay ? 900 : 5

        // 中缝拖动调宽由主窗体的窗口级覆盖层处理（见下方 seamGrips）。
        // 停靠在左边 → 中缝在右边缘、左下角跟着主窗体圆角；停靠在右边则相反。
        separatorOnRight: window.dockOnLeft
        bottomLeftRadius: (window.dockOnLeft || window.sidePanelOverlay)
                          && !window.maximized ? window.windowRadius : 0
        bottomRightRadius: (!window.dockOnLeft || window.sidePanelOverlay)
                           && !window.maximized ? window.windowRadius : 0
        topRightRadius: 0
        topLeftRadius: 0
        cornerInset: window.maximized ? 0 : window.windowRadius
        separatorWidth: window.windowBorderWidth
        separatorColor: window.windowBorderColor

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            StackLayout {
                id: dockStack
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: window.dockTabIndex

                // 文件管理器
                PanelFileBrowser {
                    id: dockFileBrowser
                    onFileActivated: function (path) {
                        app.openUrl(app.pathToUrl(path))
                        window.setView("player")
                    }
                }

                // 播放列表
                Item {
                    Column {
                        anchors.fill: parent
                        anchors.margins: 16
                        spacing: 8

                        Text {
                            text: qsTr("播放列表为空")
                            color: Mpc.text
                            font.pixelSize: 13
                        }
                        Text {
                            width: parent.width
                            wrapMode: Text.WordWrap
                            text: qsTr("把文件拖到画面里即可播放。这里可扩展为完整播放列表。")
                            color: Mpc.textDim
                            font.pixelSize: Mpc.fontSmallPx
                        }
                        MpcButton {
                            text: qsTr("打开文件…")
                            onClicked: app.requestOpenFile()
                        }
                    }
                }

                // 媒体信息
                Item {
                    Column {
                        anchors.fill: parent
                        anchors.margins: 12
                        spacing: 6

                        Repeater {
                            model: [
                                { k: qsTr("文件"), v: app.player.hasMedia ? app.player.title : "—" },
                                { k: qsTr("视频"), v: app.player.videoInfo.length > 0 ? app.player.videoInfo : "—" },
                                { k: qsTr("音频"), v: app.player.audioInfo.length > 0 ? app.player.audioInfo : "—" },
                                { k: qsTr("硬解"), v: app.player.hwdecActive ? qsTr("开启") : qsTr("关闭") },
                                { k: qsTr("源 HDR"), v: (app.player.hasMedia && app.player.sourceHdr.length > 0) ? app.player.sourceHdr : "—" },
                                { k: qsTr("输出"), v: (app.player.hasMedia && app.player.outputHdr.length > 0) ? app.player.outputHdr : "—" },
                                { k: qsTr("后端"), v: app.backendName }
                            ]
                            delegate: Row {
                                required property var modelData

                                width: parent.width
                                spacing: 8

                                Text {
                                    width: 56
                                    text: modelData.k
                                    color: Mpc.textDim
                                    font.pixelSize: Mpc.fontSmallPx
                                }
                                Text {
                                    width: parent.width - 64
                                    text: modelData.v
                                    color: Mpc.text
                                    font.pixelSize: Mpc.fontSmallPx
                                    wrapMode: Text.WrapAnywhere
                                    maximumLineCount: 2
                                    elide: Text.ElideRight
                                }
                            }
                        }
                    }
                }

                // 字幕
                Item {
                    Column {
                        anchors.fill: parent
                        anchors.margins: 16
                        spacing: 10

                        Text {
                            text: app.player.subtitleVisible ? qsTr("字幕：显示中") : qsTr("字幕：已隐藏")
                            color: Mpc.text
                            font.pixelSize: 13
                        }
                        MpcButton {
                            text: qsTr("显示 / 隐藏字幕")
                            onClicked: app.player.toggleSubtitle()
                        }
                        MpcButton {
                            text: qsTr("下一字幕轨道")
                            onClicked: app.player.cycleSubtitleTrack()
                        }
                        MpcButton {
                            text: qsTr("下一音频轨道")
                            onClicked: app.player.cycleAudioTrack()
                        }
                    }
                }
            }

            // 标签栏固定在面板底部；只有一个标签时整条隐藏。
            // 右端的切换按钮把面板挪到另一侧（等同于设置里的「侧板栏位置」）。
            PanelTabBar {
                id: dockTabBar
                Layout.fillWidth: true
                model: window.dockTabs
                currentIndex: window.dockTabIndex
                separatorWidth: window.windowBorderWidth
                separatorColor: window.windowBorderColor
                onTabClicked: function (index) { window.dockTabIndex = index }
                onSideToggleRequested: window.toggleDockSide()
            }
        }
    }

    // 悬浮模式的投影与「点外面即收起」的点击捕获层（按停靠侧镜像）
    Rectangle {
        visible: window.dockVisible && window.sidePanelOverlay
        x: window.dockOnLeft ? sidePanel.width
                             : Math.max(0, sidePanel.x - 12)
        y: sidePanel.y
        width: window.dockOnLeft ? Math.min(12, window.width - sidePanel.width)
                                 : Math.min(12, sidePanel.x)
        height: sidePanel.height
        z: 899
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0.0; color: window.dockOnLeft ? Mpc.lin("#66000000")
                                                                    : Mpc.lin("#00000000") }
            GradientStop { position: 1.0; color: window.dockOnLeft ? Mpc.lin("#00000000")
                                                                    : Mpc.lin("#66000000") }
        }
    }

    MouseArea {
        visible: window.dockVisible && window.sidePanelOverlay
        x: window.dockOnLeft ? sidePanel.width : 0
        y: sidePanel.y
        width: window.dockOnLeft ? Math.max(0, window.width - sidePanel.width)
                                 : Math.max(0, sidePanel.x)
        height: sidePanel.height
        z: 890
        onClicked: app.sidePanelVisible = false
    }

    // ---------- 进度条帧预览 ----------
    // 视频已经是场景图纹理（NativePipeline），浮层直接叠在场景里即可：
    // 不再需要「置顶 + 穿透」的独立窗口——那种窗口在无边框自绘窗口上既难对齐，
    // 又会引入合成鼠标事件（曾把进度条拽回开头）。
    readonly property real previewThumbHeight: {
        const base = Math.min(200, Math.max(96, Math.round(Math.min(window.width, window.height) * 0.28)))
        return Math.round(base * window.previewScale)
    }
    /// 交给缩略图解码器的目标高度（物理像素）：与气泡实际像素高度一致，
    /// 否则 Qt 会把小图放大 → 预览发虚。
    readonly property int previewPixelHeight:
        Math.max(32, Math.round(previewThumbHeight
                                * (window.screen ? window.screen.devicePixelRatio : 1)))
    readonly property int previewLabelMs: seekBar.requestMs
    readonly property var previewChapterInfo: seekBar.chapterAt(previewLabelMs)
    /// 左下角：固定 HH:MM:SS.MS（不再按采样模式切换成 "秒/帧" 形式，
    /// 但「按帧率取样」的网格逻辑仍然保留）。
    readonly property string previewLabel: Mpc.timeHms(previewLabelMs)
                                           + ((previewChapterInfo
                                               && previewChapterInfo.title.length > 0)
                                              ? ("  " + previewChapterInfo.title) : "")
    /// 右下角：帧率 / 当前秒内第几帧 / 全局帧号
    readonly property string previewInfo: {
        const fps = app.player.videoFps
        if (!(fps > 0))
            return ""
        const perSecond = Math.max(1, Math.round(fps))
        const globalFrame = Math.round(previewLabelMs * fps / 1000)
        const fpsText = (Math.abs(fps - Math.round(fps)) < 0.05
                         ? String(Math.round(fps)) : fps.toFixed(3))
        return fpsText + " fps  ·  " + (globalFrame % perSecond) + "/" + perSecond
               + "  ·  #" + globalFrame
    }
    readonly property bool previewVisible: seekBar.previewActive && window.visible
    /// 气泡与进度条之间的间距
    readonly property int previewGap: 10

    PreviewBubble {
        id: previewBubble
        z: 45
        visible: window.previewVisible
        thumbHeight: window.previewThumbHeight
        pixelHeight: window.previewPixelHeight
        labelText: window.previewLabel
        infoText: window.previewInfo

        // 优先放在光标右上方；右边放不下就翻到左上方
        x: {
            const gap = 16
            const right = seekBar.previewCursorSceneX + gap
            const left = seekBar.previewCursorSceneX - width - gap
            const lo = 4
            const hi = window.width - width - 4
            const want = (right + width <= window.width - 4) ? right : left
            return Math.round(Math.max(lo, Math.min(hi, want)))
        }
        // 贴着进度条上沿（即压在画面下缘，与 MPC-HC 一致），越界则往下夹
        y: {
            const above = seekBar.previewBarTopSceneY - height - window.previewGap
            const lo = window.chromeTop + 4
            const hi = window.height - height - 4
            return Math.round(Math.max(lo, Math.min(hi, above)))
        }
    }

    // ---------- 侧板栏中缝（窗口级覆盖层） ----------
    // 中缝必须**永远抓得住**，所以放在窗口根上、层级高于所有面板与画面手势层，
    // 不依赖侧板栏自己的堆叠关系（放在面板里会被画面手势层抢按下，或被面板内容覆盖；
    // 面板宽度还是绑定驱动的，拖动中会滞后一帧）。
    // 手把 16dp：面板侧 11dp（长按列表也不受影响的两个像素级边缘）、画面侧 5dp。
    readonly property int seamGripWidth: 16
    readonly property int seamGripInPanel: 11

    Repeater {
        model: [true, false]   // true = 面板停靠在左侧（中缝在它的右边缘）

        delegate: Item {
            id: seamGripItem
            required property var modelData

            readonly property bool leftSide: modelData === true
            // 只有停靠侧才有中缝：另一侧宽度恒为 0
            readonly property int panelWidth: window.dockSpan
            readonly property int seamX: leftSide ? panelWidth : window.width - panelWidth
            readonly property bool seamVisible: !window.phoneLayout && window.dockSpan > 0
                && leftSide === window.dockOnLeft

            z: 910
            visible: seamVisible
            enabled: seamVisible
            x: leftSide ? seamX - window.seamGripInPanel
                        : seamX - (window.seamGripWidth - window.seamGripInPanel)
            width: window.seamGripWidth
            y: window.sidecarTop
            height: Math.max(0, window.height - window.sidecarTop)

            MouseArea {
                id: seamArea
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton
                cursorShape: Qt.SizeHorCursor
                hoverEnabled: true
                preventStealing: true

                property real startWidth: 0
                property real startOffset: 0
                property real lastWidth: 0

                /// 指针相对**窗口固定边**的偏移：拖动中那条边在屏幕上不动。
                ///   左板栏中缝 → 固定边是窗口左边缘，直接用场景 x；
                ///   右板栏中缝 → 固定边是窗口右边缘，用「场景 x − 窗口宽」。
                /// 只用场景坐标与**窗口宽**（我们自己写下的值）：不回读窗口位置，
                /// 也不读面板自己的宽（那是绑定驱动的，拖动中会滞后一帧）。
                function seamOffset(localX) {
                    const sceneX = mapToItem(null, localX, 0).x
                    return seamGripItem.leftSide ? sceneX : (sceneX - window.width)
                }

                onPressed: function (mouse) {
                    seamArea.startWidth = seamGripItem.panelWidth
                    seamArea.lastWidth = seamArea.startWidth
                    seamArea.startOffset = seamArea.seamOffset(mouse.x)
                }

                onPositionChanged: function (mouse) {
                    if (!pressed)
                        return
                    const dx = seamArea.seamOffset(mouse.x) - seamArea.startOffset
                    const raw = seamGripItem.leftSide ? (seamArea.startWidth + dx)
                                                      : (seamArea.startWidth - dx)
                    const minW = 160
                    // 上限跟随可用空间，不能被一个比当前宽度还小的常数卡住
                    const maxW = Math.max(220, window.width - 160)
                    const want = Math.round(Math.max(minW, Math.min(maxW, raw)))
                    if (want !== Math.round(seamArea.lastWidth)) {
                        seamArea.lastWidth = want
                        window.seamAdjusting = true
                        seamIdleTimer.restart()
                        // 内边线跟随指针：画面整体平移、尺寸不变，只改主窗体尺寸
                        window.resizeDockTo(want)
                    }
                }

                function commit() {
                    seamIdleTimer.stop()
                    window.seamAdjusting = false
                    window.noteContentSettled()
                    window.savePanelWidth(window.dockSpan)
                    window.saveWindowGeometry()
                }
                onReleased: seamArea.commit()
                onCanceled: seamArea.commit()
            }
        }
    }

    // ---------- 无边框缩放手柄 ----------
    // frameless + WS_POPUP 的窗口没有系统缩放边框，Qt 的 startSystemResize() 进不了
    // 系统缩放循环（等于拖不动），所以自己按指针位移改窗口几何，各平台一致。
    // 用 DragHandler 的 centroid.scenePosition 取指针位置，再在 updateResize 里折算成
    // **屏幕坐标**（scenePosition 是窗口内坐标，窗口自己移动时会反向漂移，直接用会抖动）。
    // 边与角完全不重叠：边条让开两端 c，角块独占 2c×2c，避免抢同一块按下区域
    readonly property var resizeHandles: {
        const m = window.resizeMargin      // 边条厚度
        const c = window.resizeMargin * 2  // 角块尺寸
        return [
            { edges: Qt.LeftEdge,   x: 0,   y: c,   w: m,   h: -2 * c },
            { edges: Qt.RightEdge,  x: -m,  y: c,   w: m,   h: -2 * c },
            { edges: Qt.TopEdge,    x: c,   y: 0,   w: -2 * c, h: m },
            { edges: Qt.BottomEdge, x: c,   y: -m,  w: -2 * c, h: m },
            { edges: Qt.LeftEdge  | Qt.TopEdge,    x: 0,  y: 0,  w: c, h: c },
            { edges: Qt.RightEdge | Qt.TopEdge,    x: -c, y: 0,  w: c, h: c },
            { edges: Qt.LeftEdge  | Qt.BottomEdge, x: 0,  y: -c, w: c, h: c },
            { edges: Qt.RightEdge | Qt.BottomEdge, x: -c, y: -c, w: c, h: c }
        ]
    }

    Repeater {
        model: window.resizeHandles

        delegate: Item {
            required property var modelData
            required property int index

            z: 11
            visible: window.windowResizable
            width: modelData.w > 0 ? modelData.w : window.width + modelData.w
            height: modelData.h > 0 ? modelData.h : window.height + modelData.h
            x: modelData.x >= 0 ? modelData.x : window.width + modelData.x
            y: modelData.y >= 0 ? modelData.y : window.height + modelData.y

            DragHandler {
                target: null
                onActiveChanged: {
                    if (active)
                        window.beginResize(modelData.edges, centroid.scenePosition)
                    else
                        window.endResize()
                }
                onCentroidChanged: {
                    if (active)
                        window.updateResize(centroid.scenePosition)
                }
            }

            // 悬停时的缩放光标指示（DragHandler 的 cursorShape 只在拖动过程中生效）
            HoverHandler {
                cursorShape: {
                    const horizontal = (modelData.edges & (Qt.LeftEdge | Qt.RightEdge)) !== 0
                    const vertical = (modelData.edges & (Qt.TopEdge | Qt.BottomEdge)) !== 0
                    if (horizontal && vertical) {
                        // 「\」= 左上 / 右下两个角，「/」= 右上 / 左下两个角。
                        // 只按 LeftEdge 判断会把下面两个角判反。
                        const left = (modelData.edges & Qt.LeftEdge) !== 0
                        const top = (modelData.edges & Qt.TopEdge) !== 0
                        return (left === top) ? Qt.SizeFDiagCursor : Qt.SizeBDiagCursor
                    }
                    return horizontal ? Qt.SizeHorCursor : Qt.SizeVerCursor
                }
            }
        }
    }

    // ---------- 窗口边框 ----------
    // 圆角/方角由 DWM 裁剪（圆角外侧是真透明，不是不透明填充）；客户区最外圈再叠
    // 2 个物理像素的实线边框，随缩放变粗。用 enabled: false 的 Rectangle，只画不挡输入。
    Rectangle {
        visible: !app.fullscreen
        anchors.fill: parent
        z: 99990
        enabled: false
        color: "transparent"
        border.width: window.windowBorderWidth
        border.color: window.windowBorderColor
        radius: window.maximized ? 0 : window.windowRadius
        antialiasing: true
    }

    // ---------- 全屏 / 自动隐藏 ----------
    Timer {
        id: hideTimer
        interval: app.autohideMs
        repeat: false
        onTriggered: {
            if (app.fullscreen && app.player.playing && !controlBar.hovered)
                app.setControlsVisible(false)
        }
    }

    Connections {
        target: app

        function onUserActivity() {
            if (app.fullscreen) {
                app.showControls()
                hideTimer.restart()
            }
        }
        function onFullscreenChanged() {
            if (app.fullscreen)
                window.showFullScreen()
            else
                window.showNormal()
            app.showControls()
            if (app.fullscreen)
                hideTimer.restart()
            else
                hideTimer.stop()
        }
        function onControlsVisibleChanged() {
            if (app.controlsVisible) {
                controlBar.focusFirst()
                if (app.fullscreen && app.player.playing)
                    hideTimer.restart()
            }
        }
        function onOpenFileRequested() { window.setView("files") }
        function onMediaOpening() {
            // 系统文件选择器 / 拖放 / 命令行打开文件后，回到播放视图
            if (window.currentView !== "player")
                window.setView("player")
        }
        function onBackRequested() {
            // 悬浮侧板栏优先收起（相当于弹层失焦/Esc 关闭）
            if (window.dockVisible && window.sidePanelOverlay) {
                app.sidePanelVisible = false
                return
            }
            if (window.currentView !== "player")
                window.setView("player")
        }
        function onOpenUrlRequested() { openUrlDialog.open() }
        function onOptionsRequested(page) {
            // 单窗口：设置不再另开窗口，直接切到「设置」标签页
            window.currentView = "settings"
            app.setDialogOpen(true)
            optionsInline.openAt(page)
        }
        function onUiModeChanged() {
            // 界面模式只影响浮动面板的呈现；选项现在统一在主窗口内，无需迁移窗口
            app.showToast(window.embedded ? qsTr("已切换到内嵌面板模式")
                                          : qsTr("已切换到传统窗口模式"))
        }
        function onConfirmRequested() {
            const item = window.activeFocusItem
            if (item && item.clicked)
                item.clicked()
            else
                app.player.togglePause()
        }
        function onFocusMoveRequested(direction) {
            const item = window.activeFocusItem
            if (!item) {
                controlBar.focusFirst()
                return
            }
            const next = item.nextItemInFocusChain(direction > 0)
            if (next)
                next.forceActiveFocus()
        }
    }

    Connections {
        target: app.settings
        function onChanged(key, value) { window.settingsRevision++ }
    }


    // ---------- 打开地址 ----------
    Dialog {
        id: openUrlDialog
        modal: true
        // Android 没有独立窗口：Popup.Window 会让 IME 定位到错误的坐标
        title: qsTr("打开地址")
        anchors.centerIn: Overlay.overlay
        width: 480
        padding: 16
        closePolicy: Popup.CloseOnEscape
        // 不使用 Basic 样式的白色标题栏
        header: null
        background: Rectangle {
            color: Mpc.menuBg
            radius: app.ui.radius
            border.width: 1
            border.color: Mpc.border
        }
        onOpened: {
            app.setDialogOpen(true)
            urlField.forceActiveFocus()
        }
        onClosed: app.setDialogOpen(false)

        contentItem: ColumnLayout {
            spacing: 12

            Text {
                text: qsTr("请输入文件路径或网络地址：")
                color: Mpc.text
                font.pixelSize: Mpc.fontPx
            }
            MpcTextField {
                id: urlField
                Layout.fillWidth: true
                onAccepted: openUrlDialog.acceptUrl()
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                spacing: 8
                MpcButton {
                    text: qsTr("确定")
                    onClicked: openUrlDialog.acceptUrl()
                }
                MpcButton {
                    text: qsTr("取消")
                    onClicked: openUrlDialog.close()
                }
            }
        }

        function acceptUrl() {
            if (urlField.text.length > 0) {
                app.openUrl(urlField.text)
                close()
            }
        }
    }

    // ---------- 关于 ----------
    Dialog {
        id: aboutDialog
        modal: true
        title: qsTr("关于 cpAnyPlayer")
        anchors.centerIn: Overlay.overlay
        width: 460
        padding: 20
        closePolicy: Popup.CloseOnEscape
        header: null
        background: Rectangle {
            color: Mpc.menuBg
            radius: app.ui.radius
            border.width: 1
            border.color: Mpc.border
        }
        onOpened: app.setDialogOpen(true)
        onClosed: app.setDialogOpen(false)

        contentItem: ColumnLayout {
            spacing: 12
            Text {
                text: "cpAnyPlayer " + Qt.application.version
                color: Mpc.text
                font.pixelSize: 18
                font.bold: true
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: qsTr("交互面：Qt 6 / QML。效果面：FFmpeg + libplacebo（Vulkan）。\n渲染后端：%1").arg(app.backendName)
                color: Mpc.textDim
                font.pixelSize: Mpc.fontPx
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: qsTr("许可：LGPL-2.1-or-later。Qt 以 LGPLv3、FFmpeg/libplacebo/libass 以 LGPL 动态链接。")
                color: Mpc.textDim
                font.pixelSize: Mpc.fontSmallPx
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                MpcButton {
                    text: qsTr("确定")
                    onClicked: aboutDialog.close()
                }
            }
        }
    }

    // ---------- Toast ----------
    Rectangle {
        id: toast
        visible: opacity > 0
        opacity: app.toast.length > 0 ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: 120 } }
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 84
        width: toastText.implicitWidth + 28
        height: toastText.implicitHeight + 16
        radius: app.ui.radius
        color: Mpc.lin("#E6202020")
        border.width: 1
        border.color: Mpc.border
        Text {
            id: toastText
            anchors.centerIn: parent
            text: app.toast
            color: Mpc.text
            font.pixelSize: Mpc.fontPx
        }
    }

    // ---------- 远程虚拟光标（纯视觉，穿透所有输入） ----------
    Item {
        anchors.fill: parent
        z: 100000
        enabled: false
        RemoteCursor {
            model: app.remoteCursorFor(window)
        }
    }

    // 全屏 / 无标题栏时也能看到远程控制标记
    Rectangle {
        visible: app.remoteControlled && (!app.windowChromeAvailable || app.fullscreen)
        anchors.top: parent.top
        anchors.right: parent.right
        // 悬浮侧板栏盖住右上角时让开（只有停靠在右侧才会盖住）
        anchors.rightMargin: 10 + (window.dockVisible && window.sidePanelOverlay
                                   && !window.dockOnLeft ? window.dockOverlayWidth : 0)
        anchors.margins: 10
        z: 100001
        width: 74
        height: 20
        radius: app.ui.radius
        color: Mpc.lin("#CC7A1F1F")
        enabled: false
        Text {
            anchors.centerIn: parent
            text: "REMOTE"
            color: Mpc.lin("#FFB4B4")
            font.pixelSize: 10
            font.bold: true
        }
    }

    Component.onCompleted: {
        app.ui.attach(window)               // 绑定窗口：跟随屏幕 DPR
        window.migrateSizeUnits()           // 老配置的逻辑像素 → 100% 缩放标度（一次性）
        window.migrateDockSide()            // 旧的左右两条侧板栏 → 单条 + 停靠侧（一次性）
        window.applyWindowShape()
        if (app.windowChromeAvailable)
            window.restoreWindowGeometry()
        else
            app.sidePanelVisible = false   // 手机首屏优先显示画面
        window.geometryReady = true
        if (app.fullscreen)
            hideTimer.restart()
        window.syncResizeAspectLock()
        window.noteContentSettled()
    }
}


