import QtQuick
import QtQuick.Controls
import "../theme/MpcTheme.js" as Mpc

MenuItem {
    id: control

    implicitHeight: app.hasTouch ? 36 : Mpc.menuHeight
    padding: 0
    font.pixelSize: Mpc.fontPx

    contentItem: Text {
        leftPadding: control.checkable ? 28 : 12
        rightPadding: control.subMenu ? 28 : 12
        text: control.text
        font.pixelSize: Mpc.fontPx
        color: !control.enabled ? Mpc.textDisabled
                                : (control.highlighted ? Mpc.highlightText : Mpc.text)
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    indicator: Text {
        x: 9
        y: (control.height - height) / 2
        width: 14
        text: control.checked ? "✓" : ""
        font.pixelSize: 12
        color: control.highlighted ? Mpc.highlightText : Mpc.accent
        visible: control.checkable
    }

    arrow: Text {
        x: control.width - width - 10
        y: (control.height - height) / 2
        text: control.subMenu ? "▶" : ""
        font.pixelSize: 8
        color: control.highlighted ? Mpc.highlightText : Mpc.textDim
        visible: !!control.subMenu
    }

    background: Rectangle {
        radius: app.ui.radius
        color: control.highlighted ? Mpc.highlight : "transparent"
    }
}
