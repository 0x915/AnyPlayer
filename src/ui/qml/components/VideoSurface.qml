import QtQuick

Item {
    id: root

    Loader {
        anchors.fill: parent
        active: app.videoAvailable
        source: app.nativeVideo
                ? Qt.resolvedUrl("VideoSurfaceNative.qml")
                : Qt.resolvedUrl("VideoSurfaceFbo.qml")
    }
}
