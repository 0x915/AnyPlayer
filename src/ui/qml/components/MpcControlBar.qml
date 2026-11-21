import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../theme/MpcTheme.js" as Mpc

// MPC-HC 风格底部控制条：进度行 + 按钮行
Rectangle {
    id: root

    color: Mpc.face
    implicitHeight: app.hasTouch ? 76 : 58
    readonly property bool hovered: hoverHandler.hovered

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

    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: 6
        anchors.rightMargin: 6
        anchors.topMargin: 3
        anchors.bottomMargin: 3
        spacing: 2

        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            Text {
                text: Mpc.time(app.player.positionMs)
                color: Mpc.text
                font.pixelSize: Mpc.fontSmallPx
                horizontalAlignment: Text.AlignRight
                width: 56
            }

            MpcSeekBar {
                id: seekBar
                Layout.fillWidth: true
            }

            Text {
                text: Mpc.time(app.player.durationMs)
                color: Mpc.text
                font.pixelSize: Mpc.fontSmallPx
                width: 56
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 2

            MpcButton {
                tool: true
                text: "\u25C0\uFE0E\u25C0\uFE0E"
                font.pixelSize: 10
                toolTip: qsTr("后退 30 秒")
                onClicked: app.player.seekBy(-30000)
            }
            MpcButton {
                tool: true
                text: "\u25C0\uFE0E"
                font.pixelSize: 10
                toolTip: qsTr("后退 5 秒")
                onClicked: app.player.seekBy(-5000)
            }
            MpcButton {
                id: playButton
                tool: true
                text: app.player.playing ? "\u275A\u275A" : "\u25B6\uFE0E"
                font.pixelSize: 11
                toolTip: qsTr("播放 / 暂停（Space）")
                onClicked: app.player.togglePause()
            }
            MpcButton {
                tool: true
                text: "\u25A0"
                font.pixelSize: 10
                toolTip: qsTr("停止")
                onClicked: app.player.stop()
            }
            MpcButton {
                tool: true
                text: "\u25B6\uFE0E"
                font.pixelSize: 10
                toolTip: qsTr("前进 5 秒")
                onClicked: app.player.seekBy(5000)
            }
            MpcButton {
                tool: true
                text: "\u25B6\uFE0E\u25B6\uFE0E"
                font.pixelSize: 10
                toolTip: qsTr("前进 30 秒")
                onClicked: app.player.seekBy(30000)
            }

            Item { width: 8 }

            Text {
                text: qsTr("音量")
                font.pixelSize: Mpc.fontSmallPx
                color: Mpc.text
            }
            Slider {
                id: volumeSlider
                Layout.preferredWidth: 90
                from: 0
                to: 100
                implicitHeight: 18
                Binding on value {
                    when: !volumeSlider.pressed
                    value: app.player.volume
                    restoreMode: Binding.RestoreNone
                }
                onMoved: if (volumeSlider.pressed) app.player.setVolume(value)

                background: Rectangle {
                    x: volumeSlider.leftPadding
                    y: volumeSlider.topPadding + volumeSlider.availableHeight / 2 - height / 2
                    width: volumeSlider.availableWidth
                    height: 5
                    color: Mpc.faceSunken
                    border.width: 1
                    border.color: Mpc.border
                    Rectangle {
                        width: volumeSlider.visualPosition * parent.width
                        height: parent.height
                        color: "#8CB4E8"
                    }
                }
                handle: Rectangle {
                    x: volumeSlider.leftPadding
                       + volumeSlider.visualPosition * (volumeSlider.availableWidth - width)
                    y: volumeSlider.topPadding + volumeSlider.availableHeight / 2 - height / 2
                    width: 8
                    height: 13
                    color: Mpc.face
                    border.width: 1
                    border.color: Mpc.borderDark
                }
            }
            MpcButton {
                tool: true
                text: qsTr("静音")
                toolTip: qsTr("静音（M）")
                onClicked: app.player.setMuted(!app.player.muted)
            }

            Item { Layout.fillWidth: true }

            MpcButton {
                tool: true
                text: app.fullscreen ? qsTr("退出全屏") : qsTr("全屏")
                toolTip: qsTr("全屏（F11）")
                onClicked: app.toggleFullscreen()
            }
            MpcButton {
                tool: true
                text: qsTr("选项")
                toolTip: qsTr("选项（Ctrl+,）")
                onClicked: app.requestOptions()
            }
        }
    }
}
