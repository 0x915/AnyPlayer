import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import Cpap 1.0
import "components"
import "dialogs"
import "theme/MpcTheme.js" as Mpc

ApplicationWindow {
    id: window

    visible: true
    width: 1200
    height: 720
    minimumWidth: app.windowChromeAvailable ? 640 : 0
    minimumHeight: app.windowChromeAvailable ? 400 : 0
    color: app.nativeSurfaceMode ? "transparent" : Mpc.bg
    flags: app.windowChromeAvailable ? (Qt.Window | Qt.FramelessWindowHint) : Qt.Window
    title: app.player.hasMedia ? (app.player.title + " - cpAnyPlayer") : "cpAnyPlayer"

    property bool maximized: false
    property rect normalGeometry: Qt.rect(0, 0, 1200, 720)
    readonly property bool windowResizable:
        app.windowChromeAvailable && !window.maximized && !app.fullscreen

    function toggleMaximize() {
        if (window.maximized) {
            window.maximized = false
            if (window.normalGeometry.width > 0) {
                window.x = window.normalGeometry.x
                window.y = window.normalGeometry.y
                window.width = window.normalGeometry.width
                window.height = window.normalGeometry.height
            }
        } else {
            window.normalGeometry = Qt.rect(window.x, window.y, window.width, window.height)
            const wa = app.workArea(window)
            if (wa.width > 0) {
                window.maximized = true
                window.x = wa.x
                window.y = wa.y
                window.width = wa.width
                window.height = wa.height
            }
        }
    }

    function restoreWindowGeometry() {
        const wa = app.workArea(window)
        var w = app.settings.get("ui/windowWidth", 1200)
        var h = app.settings.get("ui/windowHeight", 720)
        if (wa.width > 0) {
            w = Math.min(w, wa.width)
            h = Math.min(h, wa.height)
        }
        if (w >= window.minimumWidth && h >= window.minimumHeight) {
            window.width = w
            window.height = h
        }
        if (wa.width > 0) {
            window.x = wa.x + Math.max(0, (wa.width - window.width) / 2)
            window.y = wa.y + Math.max(0, (wa.height - window.height) / 2)
        }
    }

    function saveWindowGeometry() {
        if (!window.maximized && !app.fullscreen) {
            app.settings.set("ui/windowWidth", window.width)
            app.settings.set("ui/windowHeight", window.height)
        }
    }

    // 原生视频平面：把窗口的物理像素尺寸同步给 mpv
    function syncNativeSurfaceSize() {
        if (!app.nativeSurfaceMode) return
        const dpr = window.screen ? window.screen.devicePixelRatio : 1
        app.updateNativeSurfaceSize(Math.round(window.width * dpr),
                                    Math.round(window.height * dpr))
    }

    onWidthChanged: syncNativeSurfaceSize()
    onHeightChanged: syncNativeSurfaceSize()

    onClosing: saveWindowGeometry()

    // ---------- 布局 ----------
    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // 自绘标题栏（无系统窗口外壳）
        Rectangle {
            id: titleBar
            Layout.fillWidth: true
            Layout.preferredHeight: 36
            visible: !app.fullscreen && app.windowChromeAvailable
            color: Mpc.face

            DragHandler {
                target: null
                onActiveChanged: {
                    if (active && !window.maximized)
                        window.startSystemMove()
                }
            }

            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton
                onDoubleClicked: window.toggleMaximize()
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 0
                spacing: 8

                Image {
                    source: "qrc:/app.png"
                    sourceSize.width: 18
                    sourceSize.height: 18
                    width: 18
                    height: 18
                }
                Text {
                    Layout.fillWidth: true
                    text: window.title
                    color: Mpc.text
                    font.pixelSize: 12
                    elide: Text.ElideRight
                }
            }

            Row {
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.bottom: parent.bottom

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
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            // 视频区域（原生视频窗口由 VideoSurface 创建）
            Item {
                id: videoArea
                Layout.fillWidth: true
                Layout.fillHeight: true

                Rectangle {
                    anchors.fill: parent
                    color: app.nativeSurfaceMode ? "transparent" : Mpc.videoBg
                }

                VideoSurface {
                    anchors.fill: parent
                }

                // 视频区域：组件级输入作用域（默认不向父级冒泡）
                InputScope {
                    anchors.fill: parent
                    scopeId: "video"
                    capturesPointer: app.player.hasMedia
                                     && !app.contextMenuOpen
                                     && !app.dialogOpen
                    capturesKeys: false
                    propagateUnhandled: false
                    bindings: [
                        { trigger: "Primary",    action: "Playback.Toggle" },
                        { trigger: "DoubleTap",  action: "App.Fullscreen" },
                        { trigger: "Secondary",  action: "Ui.ContextMenu" },
                        { trigger: "LongPress",  action: "Ui.ContextMenu" },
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
                        color: "#D8D8D8"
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
                        color: "#6E6E6E"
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

            // 右侧面板（容器）
            SidePanel {
                id: sidePanel
                Layout.preferredWidth: Math.min(320, parent.width * 0.75)
                Layout.fillHeight: true
                visible: app.sidePanelVisible && !app.fullscreen
                onCloseRequested: app.sidePanelVisible = false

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
                        text: qsTr("把文件拖到左侧画面即可播放。\n这里是一个可扩展容器，后续可以放播放列表、媒体信息、章节等。")
                        color: Mpc.textDim
                        font.pixelSize: Mpc.fontSmallPx
                    }
                }
            }
        }

        // 细进度条
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 18
            color: Mpc.face
            visible: app.fullscreen ? app.controlsVisible : true

            MpcSeekBar {
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 8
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
            visible: app.fullscreen ? app.controlsVisible : true
        }
    }

    // ---------- 无边框缩放手柄 ----------
    MouseArea {
        z: 10
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: 5
        cursorShape: Qt.SizeHorCursor
        enabled: window.windowResizable
        onPressed: window.startSystemResize(Qt.LeftEdge)
    }
    MouseArea {
        z: 10
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: 5
        cursorShape: Qt.SizeHorCursor
        enabled: window.windowResizable
        onPressed: window.startSystemResize(Qt.RightEdge)
    }
    MouseArea {
        z: 10
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: 5
        cursorShape: Qt.SizeVerCursor
        enabled: window.windowResizable
        onPressed: window.startSystemResize(Qt.TopEdge)
    }
    MouseArea {
        z: 10
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 5
        cursorShape: Qt.SizeVerCursor
        enabled: window.windowResizable
        onPressed: window.startSystemResize(Qt.BottomEdge)
    }
    MouseArea {
        z: 11
        anchors.left: parent.left
        anchors.top: parent.top
        width: 10
        height: 10
        cursorShape: Qt.SizeFDiagCursor
        enabled: window.windowResizable
        onPressed: window.startSystemResize(Qt.LeftEdge | Qt.TopEdge)
    }
    MouseArea {
        z: 11
        anchors.right: parent.right
        anchors.top: parent.top
        width: 10
        height: 10
        cursorShape: Qt.SizeBDiagCursor
        enabled: window.windowResizable
        onPressed: window.startSystemResize(Qt.RightEdge | Qt.TopEdge)
    }
    MouseArea {
        z: 11
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        width: 10
        height: 10
        cursorShape: Qt.SizeBDiagCursor
        enabled: window.windowResizable
        onPressed: window.startSystemResize(Qt.LeftEdge | Qt.BottomEdge)
    }
    MouseArea {
        z: 11
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        width: 10
        height: 10
        cursorShape: Qt.SizeFDiagCursor
        enabled: window.windowResizable
        onPressed: window.startSystemResize(Qt.RightEdge | Qt.BottomEdge)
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
        function onOpenFileRequested() { fileDialog.open() }
        function onOpenUrlRequested() { openUrlDialog.open() }
        function onOptionsRequested(page) {
            const sw = window.screen.width
            const sh = window.screen.height
            const margin = 24
            const x = window.x + (window.width - optionsDialog.width) / 2
            const y = window.y + (window.height - optionsDialog.height) / 2
            optionsDialog.initialCategory = page
            optionsDialog.x = Math.max(margin, Math.min(x, sw - optionsDialog.width - margin))
            optionsDialog.y = Math.max(margin, Math.min(y, sh - optionsDialog.height - margin))
            optionsDialog.show()
            optionsDialog.requestActivate()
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

    // ---------- 打开文件 ----------
    FileDialog {
        id: fileDialog
        title: qsTr("打开媒体文件")
        nameFilters: [qsTr("媒体文件 (*.mp4 *.mkv *.webm *.mov *.avi *.ts *.flv *.m4v)"),
                      qsTr("所有文件 (*)")]
        onAccepted: app.openUrl(selectedFile)
    }

    // ---------- 打开地址 ----------
    Dialog {
        id: openUrlDialog
        modal: true
        // Android 没有独立窗口：Popup.Window 会让 IME 定位到错误的坐标
        popupType: app.windowChromeAvailable ? Popup.Window : Popup.Item
        title: qsTr("打开地址")
        anchors.centerIn: Overlay.overlay
        width: 480
        padding: 16
        closePolicy: Popup.CloseOnEscape
        // 不使用 Basic 样式的白色标题栏
        header: null
        background: Rectangle {
            color: Mpc.menuBg
            radius: 8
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
        popupType: app.windowChromeAvailable ? Popup.Window : Popup.Item
        title: qsTr("关于 cpAnyPlayer")
        anchors.centerIn: Overlay.overlay
        width: 460
        padding: 20
        closePolicy: Popup.CloseOnEscape
        header: null
        background: Rectangle {
            color: Mpc.menuBg
            radius: 8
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
                text: qsTr("交互面：Qt 6 / QML。效果面：libmpv（gpu-next）。\n渲染后端：%1").arg(app.backendName)
                color: Mpc.textDim
                font.pixelSize: Mpc.fontPx
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: qsTr("许可：LGPL-2.1-or-later。Qt 以 LGPLv3 动态链接，libmpv 以 LGPL-2.1+ 动态链接。")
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

    OptionsDialog {
        id: optionsDialog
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
        radius: 6
        color: "#E6202020"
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

    Component.onCompleted: {
        if (app.windowChromeAvailable)
            window.restoreWindowGeometry()
        else
            app.sidePanelVisible = false   // 手机首屏优先显示画面
        window.syncNativeSurfaceSize()
        if (app.fullscreen)
            hideTimer.restart()
    }
}
