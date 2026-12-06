import QtQuick
import QtQuick.Controls
import "../theme/MpcTheme.js" as Mpc

Menu {
    id: root

    delegate: MpcMenuItem {}
    implicitWidth: 240
    padding: 4
    font.pixelSize: Mpc.fontPx
    popupType: Popup.Item

    background: Rectangle {
        implicitWidth: 240
        color: Mpc.menuBg
        radius: app.ui.radius
        border.width: 1
        border.color: Mpc.border
    }
}
