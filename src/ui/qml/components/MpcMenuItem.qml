import QtQuick
import QtQuick.Controls
import "../theme/MpcTheme.js" as Mpc

MenuItem {
    id: control

    implicitHeight: Mpc.menuHeight
    padding: 0
    font.pixelSize: Mpc.fontPx

    contentItem: Text {
        leftPadding: control.checkable ? 26 : 10
        rightPadding: control.subMenu ? 26 : 10
        text: control.text
        font.pixelSize: Mpc.fontPx
        color: !control.enabled ? Mpc.textDisabled
                                : (control.highlighted ? Mpc.highlightText : Mpc.text)
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    indicator: Text {
        x: 8
        y: (control.height - height) / 2
        width: 14
        text: control.checked ? "✓" : ""
        font.pixelSize: 12
        color: control.highlighted ? Mpc.highlightText : Mpc.text
        visible: control.checkable
    }

    arrow: Text {
        x: control.width - width - 8
        y: (control.height - height) / 2
        text: control.subMenu ? "▶" : ""
        font.pixelSize: 8
        color: control.highlighted ? Mpc.highlightText : Mpc.text
        visible: !!control.subMenu
    }

    background: Rectangle {
        color: control.highlighted ? Mpc.highlight : "transparent"
    }
}
