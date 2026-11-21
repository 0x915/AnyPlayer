import QtQuick
import QtQuick.Controls
import "../theme/MpcTheme.js" as Mpc

Menu {
    id: root

    delegate: MpcMenuItem {}
    implicitWidth: 220
    padding: 2
    topPadding: 2
    bottomPadding: 2
    font.pixelSize: Mpc.fontPx

    background: Rectangle {
        implicitWidth: 220
        color: Mpc.menuBg
        border.width: 1
        border.color: Mpc.border
    }
}
