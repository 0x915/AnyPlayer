import QtQuick
import Cpap 1.0

Item {
    NativeVideoItem {
        anchors.fill: parent
        source: app.videoSource
        visible: app.player.hasMedia
    }
}
