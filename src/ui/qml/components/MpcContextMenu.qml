import QtQuick
import QtQuick.Controls
import "../theme/MpcTheme.js" as Mpc

// 视频区域右键菜单（无菜单栏时的完整命令入口）
MpcMenu {
    id: root

    onClosed: {
        if (app.contextMenuOpen)
            app.closeContextMenu()
    }

    onAboutToShow: {
        ctxPlayPause.text = app.player.playing ? qsTr("暂停") : qsTr("播放")
        ctxSubs.checked = app.player.subtitleVisible
        ctxPanel.checked = app.sidePanelVisible
        ctxFs.text = app.fullscreen ? qsTr("退出全屏") : qsTr("全屏")

        upEwa.checked = app.settings.get("video/scale", "ewa_lanczossharp") === "ewa_lanczossharp"
        upSpline.checked = app.settings.get("video/scale", "ewa_lanczossharp") === "spline36"
        upBicubic.checked = app.settings.get("video/scale", "ewa_lanczossharp") === "bicubic"
        upNearest.checked = app.settings.get("video/scale", "ewa_lanczossharp") === "nearest"
        shOff.checked = app.settings.get("video/sharpen", 0.2) <= 0.001
        shLow.checked = Math.abs(app.settings.get("video/sharpen", 0.2) - 0.2) < 0.01
        shMid.checked = Math.abs(app.settings.get("video/sharpen", 0.2) - 0.5) < 0.01
        shHigh.checked = Math.abs(app.settings.get("video/sharpen", 0.2) - 1.0) < 0.01
        dbOn.checked = app.settings.get("video/deband", true)
        dbOff.checked = !app.settings.get("video/deband", true)
    }

    function applyOption(key, value) {
        app.settings.set(key, value)
        app.applyVideoSettings()
    }

    Connections {
        target: app
        function onContextMenuOpenChanged() {
            if (app.contextMenuOpen) {
                if (root.parent) {
                    const p = root.parent.mapFromItem(null, app.pointerPos.x, app.pointerPos.y)
                    root.popup(p.x, p.y)
                } else {
                    root.popup()
                }
            } else {
                root.close()
            }
        }
    }

    MpcMenuItem {
        text: qsTr("打开文件…")
        onTriggered: { root.close(); app.requestOpenFile() }
    }
    MpcMenuItem {
        text: qsTr("打开地址…")
        onTriggered: { root.close(); app.requestOpenUrl() }
    }

    MpcMenuSeparator {}

    MpcMenuItem {
        id: ctxPlayPause
        text: qsTr("播放")
        onTriggered: app.player.togglePause()
    }
    MpcMenuItem {
        text: qsTr("停止")
        onTriggered: app.player.stop()
    }

    MpcMenuSeparator {}

    MpcMenuItem { text: qsTr("后退 5 秒"); onTriggered: app.player.seekBy(-5000) }
    MpcMenuItem { text: qsTr("前进 5 秒"); onTriggered: app.player.seekBy(5000) }
    MpcMenuItem { text: qsTr("后退 30 秒"); onTriggered: app.player.seekBy(-30000) }
    MpcMenuItem { text: qsTr("前进 30 秒"); onTriggered: app.player.seekBy(30000) }

    MpcMenu {
        title: qsTr("逐帧")
        MpcMenuItem { text: qsTr("上一帧"); onTriggered: app.player.stepFrame(-1) }
        MpcMenuItem { text: qsTr("下一帧"); onTriggered: app.player.stepFrame(1) }
    }

    MpcMenu {
        title: qsTr("章节")
        enabled: app.player.chapters.length > 0

        Repeater {
            model: app.player.chapters

            delegate: MpcMenuItem {
                required property var modelData
                required property int index

                text: (index + 1) + ". "
                      + (modelData.title.length > 0 ? modelData.title : Mpc.time(modelData.timeMs))
                onTriggered: app.player.seekTo(modelData.timeMs)
            }
        }
    }

    MpcMenu {
        title: qsTr("字幕")
        MpcMenuItem {
            id: ctxSubs
            text: qsTr("显示字幕")
            checkable: true
            onTriggered: app.player.toggleSubtitle()
        }
        MpcMenuItem { text: qsTr("下一字幕轨道"); onTriggered: app.player.cycleSubtitleTrack() }
        MpcMenuSeparator {}
        MpcMenuItem { text: qsTr("字幕选项…"); onTriggered: app.requestOptionsAt(13) }
    }

    MpcMenu {
        title: qsTr("音频")
        MpcMenuItem {
            text: app.player.muted ? qsTr("取消静音") : qsTr("静音")
            onTriggered: app.player.setMuted(!app.player.muted)
        }
        MpcMenuItem { text: qsTr("下一音频轨道"); onTriggered: app.player.cycleAudioTrack() }
        MpcMenuSeparator {}
        MpcMenuItem { text: qsTr("音量 +5%"); onTriggered: app.player.setVolume(Math.min(100, app.player.volume + 5)) }
        MpcMenuItem { text: qsTr("音量 −5%"); onTriggered: app.player.setVolume(Math.max(0, app.player.volume - 5)) }
    }

    MpcMenu {
        title: qsTr("视频")
        MpcMenuItem {
            id: ctxFs
            text: qsTr("全屏")
            onTriggered: app.toggleFullscreen()
        }
        MpcMenuItem {
            text: qsTr("视频信息…")
            onTriggered: {
                app.showToast(qsTr("%1 · %2 · %3 · 输出 %4")
                              .arg(app.player.videoInfo)
                              .arg(app.player.audioInfo)
                              .arg(app.player.hwdecActive ? qsTr("硬解") : qsTr("软解"))
                              .arg(app.player.outputHdr))
            }
        }
        MpcMenuItem {
            text: qsTr("画面选项…")
            onTriggered: app.requestOptionsAt(10)
        }
    }

    MpcMenu {
        title: qsTr("画面")
        MpcMenu {
            title: qsTr("上采样")
            MpcMenuItem {
                id: upEwa
                text: qsTr("EWA Lanczos Sharp")
                checkable: true
                onTriggered: root.applyOption("video/scale", "ewa_lanczossharp")
            }
            MpcMenuItem {
                id: upSpline
                text: qsTr("Spline36")
                checkable: true
                onTriggered: root.applyOption("video/scale", "spline36")
            }
            MpcMenuItem {
                id: upBicubic
                text: qsTr("Bicubic")
                checkable: true
                onTriggered: root.applyOption("video/scale", "bicubic")
            }
            MpcMenuItem {
                id: upNearest
                text: qsTr("Nearest")
                checkable: true
                onTriggered: root.applyOption("video/scale", "nearest")
            }
        }
        MpcMenu {
            title: qsTr("锐化")
            MpcMenuItem {
                id: shOff
                text: qsTr("关")
                checkable: true
                onTriggered: root.applyOption("video/sharpen", 0.0)
            }
            MpcMenuItem {
                id: shLow
                text: qsTr("轻")
                checkable: true
                onTriggered: root.applyOption("video/sharpen", 0.2)
            }
            MpcMenuItem {
                id: shMid
                text: qsTr("中")
                checkable: true
                onTriggered: root.applyOption("video/sharpen", 0.5)
            }
            MpcMenuItem {
                id: shHigh
                text: qsTr("强")
                checkable: true
                onTriggered: root.applyOption("video/sharpen", 1.0)
            }
        }
        MpcMenu {
            title: qsTr("去色带")
            MpcMenuItem {
                id: dbOn
                text: qsTr("开启")
                checkable: true
                onTriggered: root.applyOption("video/deband", true)
            }
            MpcMenuItem {
                id: dbOff
                text: qsTr("关闭")
                checkable: true
                onTriggered: root.applyOption("video/deband", false)
            }
        }
    }

    MpcMenuSeparator {}

    MpcMenuItem {
        id: ctxPanel
        text: qsTr("播放列表")
        checkable: true
        onTriggered: app.sidePanelVisible = !app.sidePanelVisible
    }
    MpcMenuItem {
        text: qsTr("选项…")
        onTriggered: { root.close(); app.requestOptions() }
    }
    MpcMenuItem {
        text: qsTr("退出")
        onTriggered: app.quit()
    }
}
