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

    readonly property real duration: Math.max(1, app.player.durationMs)
    readonly property real positionFraction:
        Math.max(0, Math.min(1, app.player.positionMs / duration))
    readonly property real shownFraction: dragging ? dragFraction : positionFraction

    readonly property bool hovered: hoverHandler.hovered
    readonly property real hoverFraction: {
        if (dragging) return dragFraction
        if (!hoverHandler.hovered) return shownFraction
        return clampFraction(hoverHandler.point.position.x)
    }
    readonly property int previewMs: Math.round((dragging ? dragFraction : hoverFraction) * duration)
    readonly property var previewChapter: {
        const list = app.player.chapters
        var found = null
        for (var i = 0; i < list.length; ++i) {
            if (list[i].timeMs <= previewMs) found = list[i]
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

    // 松手后短暂保持“拖动态”，等 mpv 报出新位置再恢复跟随，避免手柄回弹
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

    // 悬停/拖动都请求缩略图（第二路解码）；限流避免频繁解码
    Timer {
        id: frameThrottle
        interval: 120
        repeat: false
        onTriggered: {
            if (app.player.previewSupported)
                app.player.requestPreviewAt(root.previewMs, 84)
        }
    }

    onPreviewMsChanged: {
        if ((root.hovered || root.dragging) && app.player.previewSupported)
            frameThrottle.restart()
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
        radius: 2
        color: "#3A3A3A"

        Rectangle {
            width: root.shownFraction * parent.width
            height: parent.height
            radius: 2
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
                color: "#E8E8E8"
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
            color: "#FFFFFF"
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

    // ---------- 预览气泡 ----------
    // 不用 Popup：Popup.Window 会在开关时向滑块补发坐标被映射为 (0,0) 的
    // 合成鼠标事件，导致拖动跳到开头。
    // 视频是原生子窗口，无法在其上叠加 QML；因此气泡放在进度条下方的
    // 工具栏区域内，并把高度限制在窗口可见范围内。
    Rectangle {
        id: previewBubble

        z: 50
        visible: root.hovered || root.dragging

        readonly property int margin: 4
        readonly property real sceneY: root.mapToItem(null, 0, root.height).y
        readonly property real windowH: root.Window.window ? root.Window.window.height : 0
        readonly property int available: windowH > 0
            ? Math.max(24, Math.round(windowH - sceneY - margin - margin))
            : 40

        x: Math.max(2, Math.min(root.width - width - 2,
                                track.x + (root.dragging ? root.dragFraction : root.hoverFraction) * track.width - width / 2))
        y: root.height + margin
        width: Math.min(root.width - 4, bubbleRow.implicitWidth + 12)
        height: Math.min(available, bubbleRow.implicitHeight + 8)
        radius: 5
        color: "#E6242424"
        border.width: 1
        border.color: "#4A4A4A"
        clip: true

        Row {
            id: bubbleRow
            anchors.centerIn: parent
            spacing: 6

            // 真实画面缩略图（第二路解码）；不支持时自动隐藏
            Image {
                anchors.verticalCenter: parent.verticalCenter
                readonly property bool hasFrame: app.player.previewSupported
                                                  && app.player.previewRevision > 0
                visible: hasFrame && status === Image.Ready
                source: hasFrame
                        ? "image://preview/thumb?" + app.player.previewRevision
                        : ""
                width: visible ? 50 : 0
                height: 28
                sourceSize.height: 56
                fillMode: Image.PreserveAspectCrop
                cache: false
                asynchronous: true
            }

            Column {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 0

                Text {
                    text: Mpc.time(root.previewMs)
                    color: Mpc.text
                    font.pixelSize: 11
                    font.bold: true
                }
                Text {
                    visible: root.previewChapter && root.previewChapter.title.length > 0
                    text: root.previewChapter ? root.previewChapter.title : ""
                    color: Mpc.textDim
                    font.pixelSize: 9
                    elide: Text.ElideRight
                    width: Math.min(150, implicitWidth)
                }
            }
        }
    }
}
