import QtQuick
import QtQuick.Controls
import "../theme/MpcTheme.js" as Mpc

Menu {
    id: root

    delegate: MpcMenuItem {}
    padding: 2
    topPadding: 2
    bottomPadding: 2
    font.pixelSize: Mpc.fontPx

    background: Rectangle {
        color: Mpc.menuBg
        border.width: 1
        border.color: Mpc.border
    }
}
