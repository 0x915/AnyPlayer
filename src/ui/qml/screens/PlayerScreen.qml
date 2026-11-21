import QtQuick
import "../components"
import "../theme/MpcTheme.js" as Mpc

Item {
    id: root

    Rectangle {
        anchors.fill: parent
        color: Mpc.videoBg
    }

    Loader {
        anchors.fill: parent
        active: app.videoAvailable
        source: "../components/VideoSurface.qml"
    }

    Column {
        visible: !app.videoAvailable
        anchors.centerIn: parent
        spacing: 8

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "cpAnyPlayer"
            color: "#C8C8C8"
            font.pixelSize: 34
            font.bold: true
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: app.backendName === "null" ? qsTr("空后端演示模式") : qsTr("未加载媒体")
            color: "#8A8A8A"
            font.pixelSize: Mpc.fontPx
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: app.player.title
            color: "#B0B0B0"
            font.pixelSize: Mpc.fontPx
        }
    }

    DropArea {
        anchors.fill: parent
        onDropped: function (drop) {
            if (drop.hasUrls && drop.urls.length > 0)
                app.openUrl(drop.urls[0])
        }
    }

    MpcContextMenu {
        id: contextMenu
    }

    function syncVideoRect() {
        const p = mapToItem(null, 0, 0)
        app.updateVideoGeometry(p.x, p.y, width, height)
    }

    onWidthChanged: syncVideoRect()
    onHeightChanged: syncVideoRect()
    Component.onCompleted: syncVideoRect()
}
