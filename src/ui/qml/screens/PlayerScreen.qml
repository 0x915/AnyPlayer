import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"
import "../theme/Theme.js" as Theme

Item {
    id: root
    focus: true

    Rectangle {
        anchors.fill: parent
        color: "#000000"
    }

    Loader {
        anchors.fill: parent
        active: app.videoAvailable
        source: "../components/VideoSurface.qml"
    }

    // 无视频后端时的占位画面
    Column {
        visible: !app.videoAvailable
        anchors.centerIn: parent
        spacing: Theme.spacingM
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("空后端演示模式")
            color: Theme.text
            font.pixelSize: Theme.fontL
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("当前后端：%1").arg(app.backendName)
            color: Theme.textDim
            font.pixelSize: Theme.fontM
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: app.player.title.length > 0 ? app.player.title : qsTr("没有媒体")
            color: Theme.accent
            font.pixelSize: Theme.fontM
        }
    }

    DropArea {
        anchors.fill: parent
        onEntered: app.showControls()
        onDropped: function (drop) {
            if (drop.hasUrls && drop.urls.length > 0)
                app.openUrl(drop.urls[0])
        }
    }

    ControlBar {
        id: controlBar
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: Theme.spacingS
        visible: app.controlsVisible
        opacity: app.controlsVisible ? 1 : 0
        Behavior on opacity {
            NumberAnimation {
                duration: app.reduceMotion ? 0 : Theme.durationMed
                easing.type: Easing.OutCubic
            }
        }
    }

    CpapContextMenu {}

    Timer {
        id: hideTimer
        interval: 3000
        repeat: false
        onTriggered: {
            if (app.player.playing && !controlBar.hovered)
                app.setControlsVisible(false)
        }
    }

    Connections {
        target: controlBar
        function onHoveredChanged() {
            if (controlBar.hovered) {
                hideTimer.stop()
            } else if (app.player.playing) {
                hideTimer.restart()
            }
        }
    }

    function poke() {
        app.showControls()
        if (app.player.playing)
            hideTimer.restart()
    }

    Connections {
        target: app
        function onUserActivity() { root.poke() }
        function onControlsVisibleChanged() {
            root.syncVideoRect()
            if (app.controlsVisible) {
                controlBar.focusFirst()
                if (app.player.playing)
                    hideTimer.restart()
            }
        }
    }

    Connections {
        target: app.player
        function onStatusChanged() {
            if (app.player.playing)
                hideTimer.restart()
        }
    }

    function syncVideoRect() {
        const barHeight = app.controlsVisible ? controlBar.height + Theme.spacingS * 2 : 0
        app.updateVideoGeometry(0, 0, width, Math.max(1, height - barHeight))
    }

    onWidthChanged: syncVideoRect()
    onHeightChanged: syncVideoRect()
    Component.onCompleted: {
        syncVideoRect()
        poke()
        if (app.controlsVisible)
            controlBar.focusFirst()
    }
}
