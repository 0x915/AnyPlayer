import QtQuick
import QtQuick.Controls
import "../theme/MpcTheme.js" as Mpc

// 现代 MPC-HC 细进度条：章节刻度 + 悬停/拖动时间与章节预览。
//
// 不用 Slider 的内置交互：内置交互在“弹出预览窗口 + 拖动”时会收到
// 合成鼠标事件（坐标被映射成 (0,0)），导致进度跳到开头。
// 这里用 MouseArea 自行处理拖动，并用真实指针位置校验合成事件。
Item {
    id: root

    implicitHeight: 18
    focus: true

    // ---------- 状态 ----------
    property bool dragging: false
    property bool resumeAfterDrag: false
    property bool dragMoved: false
    property real dragFraction: 0
    property real pendingSeek: -1

    // ---------- 帧预览采样配置（由 Main 注入，设置在 播放 → 进度条帧预览） ----------
    property string previewMode: "time"   // time | pixel | frame
    property int previewStepMs: 500       // time 模式：每格多少毫秒
    property int previewStepPx: 10        // pixel 模式：每格多少像素
    property int previewStepFps: 10       // frame 模式：每秒多少格
    /// 缩略图的目标高度（物理像素），由 Main 按气泡实际大小注入。
    property int previewPixelHeight: 200

    readonly property real duration: Math.max(1, app.player.durationMs)
    readonly property real positionFraction:
        Math.max(0, Math.min(1, app.player.positionMs / duration))
    readonly property real shownFraction: dragging ? dragFraction : positionFraction

    readonly property bool hovered: hoverHandler.hovered
    readonly property real hoverFraction: {
        if (dragging) return dragFraction
        if (!hoverHandler.hovered) return shownFraction
        // 量化到整像素：鼠标亚像素抖动不应该触发新的缩略图请求
        return clampFraction(Math.round(hoverHandler.point.position.x))
    }
    readonly property int previewMs: Math.round((dragging ? dragFraction : hoverFraction) * duration)
    /// 预览是否激活（悬停或拖动）——预览气泡由 Main 在顶层绘制。
    readonly property bool previewActive: hovered || dragging
    /// 光标在本组件内的 x（供顶层气泡定位）。
    readonly property real previewCursorX:
        track.x + (dragging ? dragFraction : hoverFraction) * track.width
    /// 场景坐标：逐级累加父项坐标。
    /// 不用 `mapToItem(null, …)`/`Window.window.contentItem`：本项目里前者返回 (0,0)
    /// 相对自身的错误结果，后者在 ApplicationWindow 内取不到（绑定为 null）。
    /// 没有 transform/旋转时累加 x/y 就是窗口内容坐标，且始终有效。
    function sceneOffset() {
        let x = 0
        let y = 0
        let it = root
        while (it) {
            x += it.x
            y += it.y
            it = it.parent
        }
        return Qt.point(x, y)
    }
    readonly property point sceneOrigin: sceneOffset()
    /// 光标/进度条在「场景坐标」下的位置——供预览气泡换算窗口/屏幕坐标。
    readonly property real previewCursorSceneX: sceneOrigin.x + previewCursorX
    readonly property real previewBarTopSceneY: sceneOrigin.y
    readonly property var previewChapter: chapterAt(previewMs)
    /// 按时间找所在章节（缩略图显示的是真实帧时间，章节应该跟帧走）。
    function chapterAt(ms) {
        const list = app.player.chapters
        var found = null
        for (var i = 0; i < list.length; ++i) {
            if (list[i].timeMs <= ms) found = list[i]
            else break
        }
        return found
    }

    function clampFraction(x) {
        const w = Math.max(1, track.width)
        return Math.max(0, Math.min(1, (x - track.x) / w))
    }

    HoverHandler { id: hoverHandler }

    Timer {
        id: seekThrottle
        interval: 70
        repeat: false
        onTriggered: {
            if (root.pendingSeek >= 0) {
                app.player.seekTo(root.pendingSeek)
                root.pendingSeek = -1
            }
        }
    }

    // 松手后短暂保持“拖动态”，等后端报出新位置再恢复跟随，避免手柄回弹
    Timer {
        id: settleTimer
        interval: 180
        repeat: false
        onTriggered: root.dragging = false
    }

    function requestSeek(fraction) {
        root.pendingSeek = Math.round(fraction * root.duration)
        if (!seekThrottle.running)
            seekThrottle.start()
    }

    // 悬停/拖动都请求缩略图（第二路解码）。
    property double lastPreviewAt: 0

    // ---------- 采样网格 ----------
    // 光标位置先落到网格上，只有「网格点变了」才取帧，次数天然被网格密度限制。
    // 三种网格（设置里可选）：
    //   time  → 固定时间步长（例：0.5 s 一格 → 只可能显示 0:00:00.500 / 0:00:01.000 …）
    //   pixel → 固定像素步长（例：10 px 一格 → 每个像素点对应一个毫秒级时间）
    //   frame → 固定取样帧率（例：10 fps → 每秒 10 格，标签显示 秒/第几帧）
    readonly property int previewGridMs: {
        if (previewMode === "frame")
            return Math.max(10, Math.round(1000 / Math.max(1, previewStepFps)))
        if (previewMode === "pixel")
            return Math.max(20, Math.round(duration / Math.max(1, track.width)
                                           * Math.max(1, previewStepPx)))
        return Math.max(50, previewStepMs)
    }

    /// 当前网格点对应的时间（毫秒）——缩略图要抓的就是这一帧
    readonly property int requestMs: {
        const dur = Math.max(1, duration)
        if (previewMode === "pixel") {
            const w = Math.max(1, track.width)
            const rel = Math.max(0, Math.min(1, (previewCursorX - track.x) / w))
            const step = Math.max(1, previewStepPx)
            const px = Math.round(rel * w / step) * step
            return Math.round(Math.min(1, px / w) * dur)
        }
        const step = previewMode === "frame"
                     ? Math.max(10, Math.round(1000 / Math.max(1, previewStepFps)))
                     : Math.max(50, previewStepMs)
        return Math.round(previewMs / step) * step
    }

    property int lastSampleMs: -1
    property bool pendingExact: false

    function requestPreviewNow(exact) {
        if (!app.player.previewSupported) return
        root.lastPreviewAt = Date.now()
        app.player.requestPreviewAt(root.requestMs, root.previewPixelHeight, exact)
    }

    function schedulePreview() {
        // 网格粗（≥ 150 ms 一格）→ 每格直接要精确帧，标签时间与画面严格对应；
        // 网格细（像素级）→ 移动中先给关键帧跟手。
        const exact = root.previewGridMs >= 150
        if (Date.now() - root.lastPreviewAt >= 60) {
            root.requestPreviewNow(exact)
        } else {
            root.pendingExact = exact
            frameThrottle.restart()
        }
        // 无论如何都在停下后补一次最终精确帧：
        // 移动中的请求会被合并成最新一次，如果没有这一枪，
        // 快速划动后可能停在某点却显示着上一张图。
        exactSettle.restart()
    }

    Timer {
        id: frameThrottle
        interval: 60
        repeat: false
        onTriggered: root.requestPreviewNow(root.pendingExact)
    }

    Timer {
        id: exactSettle
        interval: 160
        repeat: false
        // 用触发时刻的 requestMs：始终对准最后一次停留的位置
        onTriggered: root.requestPreviewNow(true)
    }

    onPreviewMsChanged: {
        if (!(root.hovered || root.dragging) || !app.player.previewSupported)
            return
        if (root.requestMs === root.lastSampleMs)
            return
        root.lastSampleMs = root.requestMs
        root.schedulePreview()
    }

    onHoveredChanged: {
        if (root.hovered && app.player.previewSupported) {
            root.lastSampleMs = -1
            root.pendingExact = root.previewGridMs >= 150
            root.requestPreviewNow(root.pendingExact)
            exactSettle.restart()
        }
    }

    // ---------- 轨道 ----------
    Rectangle {
        id: track

        anchors.left: parent.left
        anchors.right: parent.right
        anchors.leftMargin: 8
        anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        height: 4
        radius: app.ui.radius
        color: Mpc.lin("#3A3A3A")

        Rectangle {
            width: root.shownFraction * parent.width
            height: parent.height
            radius: app.ui.radius
            color: Mpc.accent
        }

        // 章节刻度
        Repeater {
            model: app.player.chapters

            delegate: Rectangle {
                required property var modelData

                x: Math.round((modelData.timeMs / root.duration) * (track.width - 1))
                y: (track.height - height) / 2
                width: 1
                height: track.height + 6
                color: Mpc.lin("#E8E8E8")
                opacity: 0.55
            }
        }

        // 悬停 / 拖动位置标记（光标所在的竖条）
        Rectangle {
            visible: root.hovered || root.dragging
            x: Math.max(0, Math.min(track.width - 2,
                                    (root.dragging ? root.dragFraction : root.hoverFraction) * track.width - 1))
            y: (track.height - height) / 2
            width: 2
            height: track.height + 6
            color: Mpc.lin("#FFFFFF")
            opacity: 0.75
        }
    }

    // 手柄：仅拖动时显示（悬停不再改变进度条外观）
    Rectangle {
        id: handle

        visible: root.dragging
        width: 12
        height: width
        radius: width / 2
        color: Mpc.accent
        x: track.x + root.shownFraction * track.width - width / 2
        anchors.verticalCenter: parent.verticalCenter
    }

    // ---------- 交互 ----------
    MouseArea {
        id: touch
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        acceptedButtons: Qt.LeftButton

        // 预览窗口由 Popup 负责显示；这里只处理拖动本身。
        onPressed: {
            settleTimer.stop()
            root.dragging = true
            root.dragMoved = false
            root.dragFraction = root.clampFraction(mouse.x)
            root.resumeAfterDrag = app.player.playing
            if (root.resumeAfterDrag)
                app.player.setPaused(true)      // 拖动期间暂停，避免位置回写打架
            root.requestSeek(root.dragFraction)
        }

        onPositionChanged: {
            if (!pressed || !root.dragging) return
            const f = root.clampFraction(mouse.x)
            // 忽略单次事件里超过半条轨道的跳变：这类事件来自
            // 弹窗/焦点切换时的合成鼠标事件（坐标为 0），会把进度拽回开头。
            if (root.dragMoved && Math.abs(f - root.dragFraction) > 0.5)
                return
            root.dragMoved = true
            root.dragFraction = f
            root.requestSeek(f)
        }

        onReleased: {
            if (!root.dragging) return
            seekThrottle.stop()
            root.pendingSeek = -1
            app.player.seekTo(Math.round(root.dragFraction * root.duration))
            if (root.resumeAfterDrag) {
                root.resumeAfterDrag = false
                app.player.setPaused(false)
            }
            settleTimer.restart()
        }

        onCanceled: {
            if (!root.dragging) return
            seekThrottle.stop()
            root.pendingSeek = -1
            if (root.resumeAfterDrag) {
                root.resumeAfterDrag = false
                app.player.setPaused(false)
            }
            root.dragging = false
        }
    }

    // 键盘：← / → 步进
    Keys.onLeftPressed: app.player.seekBy(-5000)
    Keys.onRightPressed: app.player.seekBy(5000)
}
