import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../theme/Theme.js" as Theme

Rectangle {
    id: root

    color: "#CC101114"
    implicitHeight: Theme.spacingM * 2 + Theme.hitMin(app.hasTouch)
    readonly property bool hovered: hoverHandler.hovered

    HoverHandler {
        id: hoverHandler
    }

    function focusFirst() {
        playButton.forceActiveFocus()
    }

    RowLayout {
        anchors.fill: parent
        anchors.margins: Theme.spacingM
        spacing: Theme.spacingS

        CpapButton {
            id: playButton
            text: app.player.playing ? qsTr("暂停") : qsTr("播放")
            primary: true
            onClicked: {
                app.player.togglePause()
                app.showControls()
            }
        }
        CpapButton {
            text: qsTr("−30s")
            onClicked: app.player.seekBy(-30000)
        }
        CpapButton {
            text: qsTr("+30s")
            onClicked: app.player.seekBy(30000)
        }

        SeekBar {
            Layout.fillWidth: true
        }

        Text {
            text: Theme.formatTime(app.player.positionMs) + " / "
                  + Theme.formatTime(app.player.durationMs)
            color: Theme.text
            font.pixelSize: Theme.fontS
            font.family: "Consolas"
            width: 110
            horizontalAlignment: Text.AlignHCenter
        }

        CpapButton {
            text: app.player.muted ? qsTr("取消静音") : qsTr("静音")
            onClicked: app.player.setMuted(!app.player.muted)
        }
        CpapButton {
            text: qsTr("全屏")
            onClicked: app.toggleFullscreen()
        }
        CpapButton {
            text: qsTr("设置")
            onClicked: app.requestScreen("settings")
        }
    }
}
