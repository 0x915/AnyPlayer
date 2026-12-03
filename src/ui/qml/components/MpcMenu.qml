import QtQuick
import QtQuick.Controls
import "../theme/MpcTheme.js" as Mpc

Menu {
    id: root

    delegate: MpcMenuItem {}
    implicitWidth: 240
    padding: 4
    font.pixelSize: Mpc.fontPx
    popupType: (app.windowChromeAvailable && !app.embeddedUi) ? Popup.Window : Popup.Item

    background: Rectangle {
        implicitWidth: 240
        color: Mpc.menuBg
        radius: 6
        border.width: 1
        border.color: Mpc.border
    }
}
