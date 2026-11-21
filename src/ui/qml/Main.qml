import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import "screens"
import "components"
import "dialogs"
import "theme/MpcTheme.js" as Mpc

ApplicationWindow {
    id: window

    visible: true
    width: 1000
    height: 640
    minimumWidth: 560
    minimumHeight: 360
    color: Mpc.face
    title: app.player.hasMedia ? (app.player.title + " - cpAnyPlayer") : "cpAnyPlayer"

    property var activeScreenItem: loader.item

    // ---------- 菜单栏 ----------
    menuBar: MenuBar {
        id: menuBar
        visible: !app.fullscreen

        palette.window: Mpc.face
        palette.windowText: Mpc.text
        palette.buttonText: Mpc.text
        palette.mid: "#CCE4F7"
        palette.highlight: Mpc.highlight
        palette.highlightedText: Mpc.highlightText

        background: Rectangle {
            color: Mpc.face
            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: Mpc.border
            }
        }

        MpcMenu {
            title: qsTr("文件")
            MpcMenuItem { text: qsTr("打开文件…"); onTriggered: app.requestOpenFile() }
            MpcMenuItem { text: qsTr("打开地址…"); onTriggered: app.requestOpenUrl() }
            MpcMenuSeparator {}
            MpcMenuItem { text: qsTr("退出"); onTriggered: app.quit() }
        }

        MpcMenu {
            title: qsTr("查看")
            onAboutToShow: {
                viewControls.checked = app.controlsVisible
                viewStatus.checked = app.statusBarVisible
            }
            MpcMenuItem {
                text: app.fullscreen ? qsTr("退出全屏") : qsTr("全屏")
                onTriggered: app.toggleFullscreen()
            }
            MpcMenuSeparator {}
            MpcMenuItem {
                id: viewControls
                text: qsTr("控制条")
                checkable: true
                onTriggered: app.toggleControls()
            }
            MpcMenuItem {
                id: viewStatus
                text: qsTr("状态栏")
                checkable: true
                onTriggered: app.statusBarVisible = !app.statusBarVisible
            }
            MpcMenuSeparator {}
            MpcMenuItem { text: qsTr("选项…"); onTriggered: app.requestOptions() }
        }

        MpcMenu {
            title: qsTr("播放")
            MpcMenuItem {
                text: app.player.playing ? qsTr("暂停") : qsTr("播放")
                onTriggered: app.player.togglePause()
            }
            MpcMenuItem { text: qsTr("停止"); onTriggered: app.player.stop() }
            MpcMenuSeparator {}
            MpcMenuItem { text: qsTr("后退 5 秒"); onTriggered: app.player.seekBy(-5000) }
            MpcMenuItem { text: qsTr("前进 5 秒"); onTriggered: app.player.seekBy(5000) }
            MpcMenuItem { text: qsTr("后退 30 秒"); onTriggered: app.player.seekBy(-30000) }
            MpcMenuItem { text: qsTr("前进 30 秒"); onTriggered: app.player.seekBy(30000) }
            MpcMenuSeparator {}
            MpcMenu {
                title: qsTr("逐帧")
                MpcMenuItem { text: qsTr("上一帧"); onTriggered: app.player.stepFrame(-1) }
                MpcMenuItem { text: qsTr("下一帧"); onTriggered: app.player.stepFrame(1) }
            }
            MpcMenu {
                title: qsTr("播放速度")
                MpcMenuItem { text: qsTr("加快 0.25x"); onTriggered: app.player.setSpeed(Math.min(4.0, app.player.speed + 0.25)) }
                MpcMenuItem { text: qsTr("减慢 0.25x"); onTriggered: app.player.setSpeed(Math.max(0.25, app.player.speed - 0.25)) }
                MpcMenuItem { text: qsTr("正常速度"); onTriggered: app.player.setSpeed(1.0) }
            }
        }

        MpcMenu {
            title: qsTr("导航")
            MpcMenuItem { text: qsTr("跳转到开始"); onTriggered: app.player.seekTo(0) }
            MpcMenuItem { text: qsTr("跳转到结尾"); onTriggered: app.player.seekTo(app.player.durationMs) }
            MpcMenuSeparator {}
            MpcMenuItem { text: qsTr("后退 10%"); onTriggered: app.player.seekBy(-app.player.durationMs / 10) }
            MpcMenuItem { text: qsTr("前进 10%"); onTriggered: app.player.seekBy(app.player.durationMs / 10) }
        }

        MpcMenu {
            title: qsTr("音频")
            MpcMenuItem {
                text: app.player.muted ? qsTr("取消静音") : qsTr("静音")
                onTriggered: app.player.setMuted(!app.player.muted)
            }
            MpcMenuItem { text: qsTr("音量 +5%"); onTriggered: app.player.setVolume(Math.min(100, app.player.volume + 5)) }
            MpcMenuItem { text: qsTr("音量 −5%"); onTriggered: app.player.setVolume(Math.max(0, app.player.volume - 5)) }
            MpcMenuSeparator {}
            MpcMenuItem { text: qsTr("下一音频轨道"); onTriggered: app.player.cycleAudioTrack() }
        }

        MpcMenu {
            title: qsTr("字幕")
            onAboutToShow: subsCheck.checked = app.player.subtitleVisible
            MpcMenuItem {
                id: subsCheck
                text: qsTr("显示字幕")
                checkable: true
                onTriggered: app.player.toggleSubtitle()
            }
            MpcMenuItem { text: qsTr("下一字幕轨道"); onTriggered: app.player.cycleSubtitleTrack() }
            MpcMenuSeparator {}
            MpcMenuItem { text: qsTr("字幕选项…"); onTriggered: app.requestOptionsAt(3) }
        }

        MpcMenu {
            title: qsTr("帮助")
            MpcMenuItem { text: qsTr("关于 cpAnyPlayer"); onTriggered: aboutDialog.open() }
        }
    }

    // ---------- 内容 + 底部 ----------
    Item {
        id: contentRoot
        anchors.fill: parent

        readonly property int reservedBars: app.fullscreen
            ? 0
            : ((controlBar.visible ? controlBar.height : 0)
               + (statusBar.visible ? statusBar.height : 0))

        ColumnLayout {
            anchors.fill: parent
            anchors.bottomMargin: contentRoot.reservedBars
            spacing: 0

            Loader {
                id: loader
                Layout.fillWidth: true
                Layout.fillHeight: true
                sourceComponent: app.screen === "player" ? playerComponent : homeComponent
                onLoaded: {
                    if (app.screen === "player" && app.controlsVisible)
                        controlBar.focusFirst()
                }
            }
        }

        // 全屏时叠加在视频上；窗口模式时占据底部空间
        Column {
            id: bars
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom

            MpcControlBar {
                id: controlBar
                width: parent.width
                visible: app.fullscreen ? app.controlsVisible : true
            }
            MpcStatusBar {
                id: statusBar
                width: parent.width
                visible: app.statusBarVisible && (app.fullscreen ? app.controlsVisible : true)
            }
        }
    }

    Component { id: playerComponent; PlayerScreen {} }
    Component { id: homeComponent; HomeScreen {} }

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
            if (app.controlsVisible && app.fullscreen) {
                controlBar.focusFirst()
                hideTimer.restart()
            } else if (app.controlsVisible) {
                controlBar.focusFirst()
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
            if (item && item.clicked) {
                item.clicked()
            } else if (app.screen === "player") {
                app.player.togglePause()
            }
        }
        function onFocusMoveRequested(direction) {
            const item = window.activeFocusItem
            if (!item) {
                if (loader.item)
                    loader.item.forceActiveFocus()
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
        title: qsTr("打开地址")
        anchors.centerIn: Overlay.overlay
        width: 460
        padding: 12
        closePolicy: Popup.CloseOnEscape
        background: Rectangle {
            color: Mpc.face
            border.width: 1
            border.color: "#7A7A7A"
        }
        onOpened: {
            app.setDialogOpen(true)
            urlField.forceActiveFocus()
        }
        onClosed: app.setDialogOpen(false)

        contentItem: ColumnLayout {
            spacing: 10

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
                spacing: 6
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
        width: 420
        padding: 16
        closePolicy: Popup.CloseOnEscape
        background: Rectangle {
            color: Mpc.face
            border.width: 1
            border.color: "#7A7A7A"
        }
        onOpened: app.setDialogOpen(true)
        onClosed: app.setDialogOpen(false)

        contentItem: ColumnLayout {
            spacing: 10
            Text {
                text: "cpAnyPlayer " + Qt.application.version
                color: Mpc.text
                font.pixelSize: 16
                font.bold: true
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: qsTr("交互面：Qt 6 / QML。效果面：libmpv。\n渲染后端：%1").arg(app.backendName)
                color: Mpc.textDim
                font.pixelSize: Mpc.fontPx
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: qsTr("本程序以 LGPL-2.1-or-later 发布。Qt 以 LGPLv3 动态链接，libmpv 以 LGPL-2.1+ 动态链接。")
                color: Mpc.textDim
                font.pixelSize: Mpc.fontSmallPx
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                MpcButton { text: qsTr("确定"); onClicked: aboutDialog.close() }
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
        anchors.bottomMargin: 90
        width: toastText.implicitWidth + 24
        height: toastText.implicitHeight + 12
        color: "#FFFFE1"
        border.width: 1
        border.color: "#7A7A7A"
        Text {
            id: toastText
            anchors.centerIn: parent
            text: app.toast
            color: Mpc.text
            font.pixelSize: Mpc.fontPx
        }
    }

    Component.onCompleted: {
        if (app.fullscreen)
            hideTimer.restart()
    }
}
