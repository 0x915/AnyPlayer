import QtQuick
import QtQuick.Controls
import "../theme/Theme.js" as Theme

Popup {
    id: root

    modal: true
    visible: false
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    anchors.centerIn: parent
    width: 280
    padding: Theme.spacingM
    background: Rectangle {
        color: Theme.surface
        radius: Theme.radiusL
        border.width: 1
        border.color: "#2E323A"
    }

    onClosed: {
        if (app.contextMenuOpen)
            app.closeContextMenu()
    }

    Connections {
        target: app
        function onContextMenuOpenChanged() {
            if (app.contextMenuOpen)
                root.open()
            else
                root.close()
        }
    }

    Column {
        spacing: Theme.spacingS
        width: parent.width

        CpapButton {
            width: parent.width
            text: app.player.playing ? qsTr("暂停") : qsTr("播放")
            primary: true
            onClicked: {
                app.player.togglePause()
                root.close()
            }
        }
        CpapButton {
            width: parent.width
            text: app.player.muted ? qsTr("取消静音") : qsTr("静音")
            onClicked: {
                app.player.setMuted(!app.player.muted)
                root.close()
            }
        }
        CpapButton {
            width: parent.width
            text: qsTr("全屏")
            onClicked: {
                app.toggleFullscreen()
                root.close()
            }
        }
        CpapButton {
            width: parent.width
            text: qsTr("设置")
            onClicked: {
                app.requestScreen("settings")
                root.close()
            }
        }
        CpapButton {
            width: parent.width
            text: qsTr("返回")
            onClicked: {
                app.back()
                root.close()
            }
        }
    }
}
