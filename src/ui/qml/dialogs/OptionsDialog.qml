import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"
import "../theme/MpcTheme.js" as Mpc

// MPC-HC 风格选项窗口：左侧分类 + 右侧页面 + 确定/取消/应用
Window {
    id: dialog

    property bool dirty: false
    property int initialCategory: 0

    width: 720
    height: 500
    minimumWidth: 640
    minimumHeight: 420
    color: Mpc.face
    title: qsTr("选项")
    flags: Qt.Dialog
    modality: Qt.ApplicationModal
    visible: false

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

    // ---------- 草稿 ----------
    QtObject {
        id: draft
        property bool rememberPosition: true
        property int defaultVolume: 100
        property bool mutedOnStart: false
        property bool subtitleVisible: true
        property int subtitleFontSize: 55
        property bool statusBar: true
        property int autohideMs: 3000
    }

    function loadDraft() {
        draft.rememberPosition = app.settings.get("playback/rememberPosition", true)
        draft.defaultVolume = Math.round(app.settings.get("audio/volume", 100))
        draft.mutedOnStart = app.settings.get("audio/muted", false)
        draft.subtitleVisible = app.settings.get("subtitles/visible", true)
        draft.subtitleFontSize = app.settings.get("subtitles/fontSize", 55)
        draft.statusBar = app.statusBarVisible
        draft.autohideMs = app.autohideMs

        cbRemember.checked = draft.rememberPosition
        cbMuted.checked = draft.mutedOnStart
        cbSubVisible.checked = draft.subtitleVisible
        cbStatusBar.checked = draft.statusBar
        slVolume.value = draft.defaultVolume
        slSubSize.value = draft.subtitleFontSize
        slAutohide.value = draft.autohideMs

        dirty = false
    }

    function applyDraft() {
        app.settings.set("playback/rememberPosition", draft.rememberPosition)
        app.settings.set("audio/volume", draft.defaultVolume)
        app.player.setVolume(draft.defaultVolume)
        app.settings.set("audio/muted", draft.mutedOnStart)
        app.player.setMuted(draft.mutedOnStart)
        app.setStatusBarVisible(draft.statusBar)
        app.setAutohideMs(draft.autohideMs)
        app.applySubtitleStyle(draft.subtitleFontSize, draft.subtitleVisible)
        app.settings.sync()
        dirty = false
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 10
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 8

            // 左侧分类
            Rectangle {
                Layout.preferredWidth: 160
                Layout.fillHeight: true
                color: "#FFFFFF"
                border.width: 1
                border.color: Mpc.border

                ListView {
                    id: categoryList
                    anchors.fill: parent
                    anchors.margins: 1
                    focus: true
                    model: [qsTr("播放器"), qsTr("视频"), qsTr("音频"),
                            qsTr("字幕"), qsTr("界面"), qsTr("快捷键"), qsTr("关于")]
                    currentIndex: 0
                    boundsBehavior: Flickable.StopAtBounds

                    delegate: Rectangle {
                        width: categoryList.width
                        height: 26
                        color: ListView.isCurrentItem ? Mpc.highlight : "transparent"

                        Text {
                            anchors.left: parent.left
                            anchors.leftMargin: 8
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
                        spacing: 12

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
                                text: qsTr("渲染、HDR 与硬件解码信息位于“视频”页；音量与音频输出位于“音频”页。")
                                color: Mpc.textDim
                                font.pixelSize: Mpc.fontSmallPx
                            }
                        }

                        Item { width: 1; height: 1 }
                    }
                }

                // ---------- 视频 ----------
                Item {
                    Column {
                        anchors.fill: parent
                        spacing: 12

                        MpcGroupBox {
                            width: parent.width
                            title: qsTr("渲染")
                            Grid {
                                columns: 2
                                columnSpacing: 24
                                rowSpacing: 6
                                Text { text: qsTr("渲染后端"); color: Mpc.textDim; font.pixelSize: Mpc.fontPx }
                                Text { text: app.backendName; color: Mpc.text; font.pixelSize: Mpc.fontPx }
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
                                Text { text: qsTr("视频"); color: Mpc.textDim; font.pixelSize: Mpc.fontPx }
                                Text {
                                    text: app.player.videoInfo.length > 0 ? app.player.videoInfo : "—"
                                    color: Mpc.text
                                    font.pixelSize: Mpc.fontPx
                                }
                            }
                        }

                        MpcGroupBox {
                            width: parent.width
                            title: qsTr("HDR")
                            MpcCheckBox {
                                text: qsTr("启用 HDR 直通")
                                enabled: false
                                checked: false
                            }
                            Text {
                                width: parent.width
                                wrapMode: Text.WordWrap
                                text: qsTr("HDR 直通需要独立的 10bit PQ 交换链，计划在 v1.0 提供。v0.1 统一使用 SDR 渲染路径并对 HDR 源做 tone mapping。")
                                color: Mpc.textDim
                                font.pixelSize: Mpc.fontSmallPx
                            }
                        }

                        Item { width: 1; height: 1 }
                    }
                }

                // ---------- 音频 ----------
                Item {
                    Column {
                        anchors.fill: parent
                        spacing: 12

                        MpcGroupBox {
                            width: parent.width
                            title: qsTr("输出")
                            Row {
                                width: parent.width
                                spacing: 8
                                Text {
                                    text: qsTr("默认音量")
                                    color: Mpc.text
                                    font.pixelSize: Mpc.fontPx
                                    width: 90
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                                MpcSlider {
                                    id: slVolume
                                    width: parent.width - 150
                                    from: 0
                                    to: 100
                                    stepSize: 1
                                    onMoved: {
                                        draft.defaultVolume = Math.round(value)
                                        dialog.dirty = true
                                    }
                                }
                                Text {
                                    text: draft.defaultVolume + "%"
                                    color: Mpc.text
                                    font.pixelSize: Mpc.fontPx
                                    width: 44
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                            }
                            MpcCheckBox {
                                id: cbMuted
                                text: qsTr("启动时静音")
                                onToggled: {
                                    draft.mutedOnStart = checked
                                    dialog.dirty = true
                                }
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
                        spacing: 12

                        MpcGroupBox {
                            width: parent.width
                            title: qsTr("字幕")
                            MpcCheckBox {
                                id: cbSubVisible
                                text: qsTr("默认显示字幕")
                                onToggled: {
                                    draft.subtitleVisible = checked
                                    dialog.dirty = true
                                }
                            }
                            Row {
                                width: parent.width
                                spacing: 8
                                Text {
                                    text: qsTr("字号")
                                    color: Mpc.text
                                    font.pixelSize: Mpc.fontPx
                                    width: 90
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                                MpcSlider {
                                    id: slSubSize
                                    width: parent.width - 150
                                    from: 20
                                    to: 100
                                    stepSize: 1
                                    onMoved: {
                                        draft.subtitleFontSize = Math.round(value)
                                        dialog.dirty = true
                                    }
                                }
                                Text {
                                    text: draft.subtitleFontSize
                                    color: Mpc.text
                                    font.pixelSize: Mpc.fontPx
                                    width: 44
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                            }
                            Text {
                                width: parent.width
                                wrapMode: Text.WordWrap
                                text: qsTr("字幕由 libmpv（libass）渲染；在 HDR 模式下按 203 nits 参考白绘制。")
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
                        spacing: 12

                        MpcGroupBox {
                            width: parent.width
                            title: qsTr("窗口")
                            MpcCheckBox {
                                id: cbStatusBar
                                text: qsTr("显示状态栏")
                                onToggled: {
                                    draft.statusBar = checked
                                    dialog.dirty = true
                                }
                            }
                        }

                        MpcGroupBox {
                            width: parent.width
                            title: qsTr("全屏")
                            Row {
                                width: parent.width
                                spacing: 8
                                Text {
                                    text: qsTr("自动隐藏控制条")
                                    color: Mpc.text
                                    font.pixelSize: Mpc.fontPx
                                    width: 120
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                                MpcSlider {
                                    id: slAutohide
                                    width: parent.width - 200
                                    from: 1000
                                    to: 10000
                                    stepSize: 500
                                    onMoved: {
                                        draft.autohideMs = Math.round(value)
                                        dialog.dirty = true
                                    }
                                }
                                Text {
                                    text: (draft.autohideMs / 1000).toFixed(1) + " s"
                                    color: Mpc.text
                                    font.pixelSize: Mpc.fontPx
                                    width: 60
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                            }
                        }

                        MpcGroupBox {
                            width: parent.width
                            title: qsTr("语言")
                            Text {
                                text: qsTr("简体中文")
                                color: Mpc.text
                                font.pixelSize: Mpc.fontPx
                            }
                            Text {
                                width: parent.width
                                wrapMode: Text.WordWrap
                                text: qsTr("多语言界面计划在 v0.2 接入 Qt Linguist。")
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
                            text: qsTr("当前版本的默认快捷键（重绑定在 v0.2 提供）")
                            color: Mpc.textDim
                            font.pixelSize: Mpc.fontSmallPx
                        }

                        Rectangle {
                            width: parent.width
                            height: parent.height - 30
                            color: "#FFFFFF"
                            border.width: 1
                            border.color: Mpc.border

                            ListView {
                                anchors.fill: parent
                                anchors.margins: 1
                                clip: true
                                model: [
                                    [qsTr("播放 / 暂停"), "Space / K"],
                                    [qsTr("快退 / 快进 5 秒"), "← / →"],
                                    [qsTr("快退 / 快进 30 秒"), "Ctrl+← / Ctrl+→"],
                                    [qsTr("音量 + / −"), "↑ / ↓"],
                                    [qsTr("静音"), "M"],
                                    [qsTr("全屏"), "F11 / F / Alt+Enter"],
                                    [qsTr("显示 / 隐藏字幕"), "C"],
                                    [qsTr("下一字幕轨道"), "V"],
                                    [qsTr("下一音频轨道"), "B"],
                                    [qsTr("打开文件"), "Ctrl+O"],
                                    [qsTr("选项"), "Ctrl+,"],
                                    [qsTr("返回"), "Esc"],
                                    [qsTr("退出"), "Ctrl+Q / Alt+F4"]
                                ]
                                delegate: Rectangle {
                                    width: ListView.view.width
                                    height: 24
                                    color: index % 2 === 0 ? "#FFFFFF" : "#F4F4F4"
                                    Text {
                                        anchors.left: parent.left
                                        anchors.leftMargin: 8
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: modelData[0]
                                        color: Mpc.text
                                        font.pixelSize: Mpc.fontPx
                                    }
                                    Text {
                                        anchors.right: parent.right
                                        anchors.rightMargin: 8
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: modelData[1]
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
                            font.pixelSize: 16
                            font.bold: true
                        }
                        Text {
                            width: parent.width
                            wrapMode: Text.WordWrap
                            text: qsTr("交互面：Qt 6 / QML（输入、文本输入、焦点、无障碍）。\n效果面：libmpv（解码、渲染、音频输出）。\n业务代码不包含任何平台判断。")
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

        // 底部按钮
        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            Text {
                Layout.fillWidth: true
                text: dialog.dirty ? qsTr("设置已修改") : ""
                color: Mpc.textDim
                font.pixelSize: Mpc.fontSmallPx
            }

            MpcButton {
                text: qsTr("确定")
                implicitWidth: 84
                onClicked: {
                    dialog.applyDraft()
                    dialog.close()
                }
            }
            MpcButton {
                text: qsTr("取消")
                implicitWidth: 84
                onClicked: dialog.close()
            }
            MpcButton {
                text: qsTr("应用")
                implicitWidth: 84
                enabled: dialog.dirty
                onClicked: dialog.applyDraft()
            }
        }
    }
}
