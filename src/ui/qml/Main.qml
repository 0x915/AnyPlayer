import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import "components"
import "dialogs"
import "theme/MpcTheme.js" as Mpc

ApplicationWindow {
    id: window

    visible: true
    width: 1200
    height: 720
    minimumWidth: 640
    minimumHeight: 400
    color: Mpc.bg
    title: app.player.hasMedia ? (app.player.title + " - cpAnyPlayer") : "cpAnyPlayer"

    // ---------- 布局 ----------
    ColumnLayout {
        anchors.fill: parent
        spacing: 0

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
                    color: Mpc.videoBg
                }

                VideoSurface {
                    anchors.fill: parent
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
                        text: qsTr("将文件拖放到此处，或点击打开文件")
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

                function syncVideoRect() {
                    const p = mapToItem(null, 0, 0)
                    app.updateVideoGeometry(p.x, p.y, width, height)
                }

                onWidthChanged: syncVideoRect()
                onHeightChanged: syncVideoRect()
                Component.onCompleted: syncVideoRect()
            }

            // 右侧面板（容器）
            SidePanel {
                id: sidePanel
                Layout.preferredWidth: 320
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
        }

        // 工具栏
        MpcControlBar {
            id: controlBar
            Layout.fillWidth: true
            Layout.preferredHeight: 44
            visible: app.fullscreen ? app.controlsVisible : true
        }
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
        popupType: Popup.Window
        title: qsTr("打开地址")
        anchors.centerIn: Overlay.overlay
        width: 480
        padding: 16
        closePolicy: Popup.CloseOnEscape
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
        popupType: Popup.Window
        title: qsTr("关于 cpAnyPlayer")
        anchors.centerIn: Overlay.overlay
        width: 460
        padding: 20
        closePolicy: Popup.CloseOnEscape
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
        if (app.fullscreen)
            hideTimer.restart()
    }
}
