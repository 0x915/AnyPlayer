import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Cpap 1.0
import "../theme/MpcTheme.js" as Mpc

// 现代 MPC-HC 底部工具栏
Rectangle {
    id: root

    color: Mpc.face
    implicitHeight: 44
    readonly property bool hovered: hoverHandler.hovered
    // 窄屏（手机竖屏）只保留核心按钮，避免工具栏溢出
    readonly property bool compact: root.width < 720

    HoverHandler { id: hoverHandler }

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: 1
        color: Mpc.border
    }

    function focusFirst() {
        playButton.forceActiveFocus()
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 8
        anchors.rightMargin: 10
        spacing: 2

        MpcIconButton {
            iconSource: "qrc:/icons/folder.svg"
            toolTip: qsTr("打开文件（Ctrl+O）")
            onClicked: app.requestOpenFile()
        }
        MpcIconButton {
            iconSource: "qrc:/icons/rewind.svg"
            toolTip: qsTr("后退 30 秒")
            visible: !root.compact
            onClicked: app.player.seekBy(-30000)
        }
        MpcIconButton {
            iconSource: "qrc:/icons/prev.svg"
            toolTip: qsTr("后退 5 秒")
            visible: !root.compact
            onClicked: app.player.seekBy(-5000)
        }
        MpcIconButton {
            id: playButton
            iconSource: app.player.playing ? "qrc:/icons/pause.svg" : "qrc:/icons/play.svg"
            toolTip: qsTr("播放 / 暂停（Space）")
            onClicked: app.player.togglePause()
        }
        MpcIconButton {
            iconSource: "qrc:/icons/stop.svg"
            toolTip: qsTr("停止")
            onClicked: app.player.stop()
        }
        MpcIconButton {
            iconSource: "qrc:/icons/next.svg"
            toolTip: qsTr("前进 5 秒")
            visible: !root.compact
            onClicked: app.player.seekBy(5000)
        }
        MpcIconButton {
            iconSource: "qrc:/icons/forward.svg"
            toolTip: qsTr("前进 30 秒")
            visible: !root.compact
            onClicked: app.player.seekBy(30000)
        }

        Item { width: 10 }

        Text {
            text: Mpc.time(app.player.positionMs) + " / " + Mpc.time(app.player.durationMs)
            color: Mpc.textDim
            font.pixelSize: Mpc.fontSmallPx
            width: root.compact ? 88 : 104
            horizontalAlignment: Text.AlignLeft
        }

        Item { Layout.fillWidth: true }

        MpcIconButton {
            iconSource: app.player.muted ? "qrc:/icons/mute.svg" : "qrc:/icons/volume.svg"
            toolTip: app.player.muted ? qsTr("取消静音（M）") : qsTr("静音（M）")
            onClicked: app.player.setMuted(!app.player.muted)
        }
        MpcSlider {
            id: volumeSlider
            Layout.preferredWidth: 92
            visible: !root.compact
            from: 0
            to: 100
            implicitHeight: 18
            Binding on value {
                when: !volumeSlider.pressed
                value: app.player.volume
                restoreMode: Binding.RestoreNone
            }
            onMoved: app.player.setVolume(value)
        }
        Text {
            text: Math.round(app.player.volume) + "%"
            color: Mpc.textDim
            font.pixelSize: Mpc.fontSmallPx
            width: 38
            visible: !root.compact
        }

        Item { width: 6 }

        MpcIconButton {
            iconSource: "qrc:/icons/playlist.svg"
            toolTip: qsTr("播放列表")
            active: app.sidePanelVisible
            onClicked: app.sidePanelVisible = !app.sidePanelVisible
        }
        MpcIconButton {
            iconSource: "qrc:/icons/fullscreen.svg"
            toolTip: app.fullscreen ? qsTr("退出全屏（Esc）") : qsTr("全屏（F11）")
            active: app.fullscreen
            onClicked: app.toggleFullscreen()
        }
        MpcIconButton {
            iconSource: "qrc:/icons/settings.svg"
            toolTip: qsTr("选项（Ctrl+,）")
            onClicked: app.requestOptions()
        }
    }

    // 工具栏输入槽（按钮自行处理；未来可绑定滚轮/右键）
    InputScope {
        anchors.fill: parent
        scopeId: "toolbar"
        capturesPointer: false
    }
}
