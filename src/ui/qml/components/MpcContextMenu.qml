import QtQuick
import QtQuick.Controls
import "../theme/MpcTheme.js" as Mpc

// 视频区域右键菜单（MPC-HC 结构）
MpcMenu {
    id: root

    property int autohideMs: 3000

    onClosed: {
        if (app.contextMenuOpen)
            app.closeContextMenu()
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
        text: app.player.playing ? qsTr("暂停") : qsTr("播放")
        onTriggered: {
            app.player.togglePause()
            root.close()
        }
    }
    MpcMenuItem {
        text: qsTr("停止")
        onTriggered: {
            app.player.stop()
            root.close()
        }
    }

    MpcMenuSeparator {}

    MpcMenuItem {
        text: qsTr("后退 5 秒")
        onTriggered: {
            app.player.seekBy(-5000)
            root.close()
        }
    }
    MpcMenuItem {
        text: qsTr("前进 5 秒")
        onTriggered: {
            app.player.seekBy(5000)
            root.close()
        }
    }
    MpcMenuItem {
        text: qsTr("后退 30 秒")
        onTriggered: {
            app.player.seekBy(-30000)
            root.close()
        }
    }
    MpcMenuItem {
        text: qsTr("前进 30 秒")
        onTriggered: {
            app.player.seekBy(30000)
            root.close()
        }
    }

    MpcMenu {
        title: qsTr("逐帧")
        MpcMenuItem {
            text: qsTr("上一帧")
            onTriggered: {
                app.player.stepFrame(-1)
                root.close()
            }
        }
        MpcMenuItem {
            text: qsTr("下一帧")
            onTriggered: {
                app.player.stepFrame(1)
                root.close()
            }
        }
    }

    MpcMenu {
        title: qsTr("字幕")
        MpcMenuItem {
            text: qsTr("显示字幕")
            checkable: true
            Binding on checked {
                value: app.player.subtitleVisible
                restoreMode: Binding.RestoreNone
            }
            onTriggered: app.player.toggleSubtitle()
        }
        MpcMenuItem {
            text: qsTr("下一字幕轨道")
            onTriggered: app.player.cycleSubtitleTrack()
        }
    }

    MpcMenu {
        title: qsTr("音频")
        MpcMenuItem {
            text: app.player.muted ? qsTr("取消静音") : qsTr("静音")
            onTriggered: app.player.setMuted(!app.player.muted)
        }
        MpcMenuItem {
            text: qsTr("下一音频轨道")
            onTriggered: app.player.cycleAudioTrack()
        }
        MpcMenuSeparator {}
        MpcMenuItem {
            text: qsTr("音量 +5%")
            onTriggered: app.player.setVolume(Math.min(100, app.player.volume + 5))
        }
        MpcMenuItem {
            text: qsTr("音量 −5%")
            onTriggered: app.player.setVolume(Math.max(0, app.player.volume - 5))
        }
    }

    MpcMenu {
        title: qsTr("视频")
        MpcMenuItem {
            text: app.fullscreen ? qsTr("退出全屏") : qsTr("全屏")
            onTriggered: app.toggleFullscreen()
        }
        MpcMenuItem {
            text: qsTr("视频信息…")
            onTriggered: {
                app.showToast(qsTr("%1 · %2 · %3")
                              .arg(app.player.videoInfo)
                              .arg(app.player.audioInfo)
                              .arg(app.player.hwdecActive ? qsTr("硬解") : qsTr("软解")))
                root.close()
            }
        }
    }

    MpcMenu {
        title: qsTr("播放")
        MpcMenuItem {
            text: qsTr("播放速度 +0.25x")
            onTriggered: app.player.setSpeed(Math.min(4.0, app.player.speed + 0.25))
        }
        MpcMenuItem {
            text: qsTr("播放速度 −0.25x")
            onTriggered: app.player.setSpeed(Math.max(0.25, app.player.speed - 0.25))
        }
        MpcMenuItem {
            text: qsTr("正常速度")
            onTriggered: app.player.setSpeed(1.0)
        }
    }

    MpcMenuSeparator {}

    MpcMenuItem {
        text: qsTr("控制条")
        checkable: true
        Binding on checked {
            value: app.controlsVisible
            restoreMode: Binding.RestoreNone
        }
        onTriggered: app.toggleControls()
    }
    MpcMenuItem {
        text: qsTr("状态栏")
        checkable: true
        Binding on checked {
            value: app.settings.get("ui/statusBar", true)
            restoreMode: Binding.RestoreNone
        }
        onTriggered: {
            app.settings.set("ui/statusBar", !app.settings.get("ui/statusBar", true))
            root.close()
        }
    }

    MpcMenuSeparator {}

    MpcMenuItem {
        text: qsTr("选项…")
        onTriggered: {
            root.close()
            app.requestOptions()
        }
    }
    MpcMenuItem {
        text: qsTr("退出")
        onTriggered: app.quit()
    }
}
