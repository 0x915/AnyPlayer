import QtQuick
import QtQuick.Controls
import "../theme/MpcTheme.js" as Mpc

CheckBox {
    id: root

    font.pixelSize: Mpc.fontPx
    spacing: 8
    implicitHeight: app.hasTouch ? 36 : 22

    contentItem: Text {
        text: root.text
        font: root.font
        color: root.enabled ? Mpc.text : Mpc.textDisabled
        leftPadding: root.indicator.width + root.spacing
        verticalAlignment: Text.AlignVCenter
    }

    indicator: Rectangle {
        x: 0
        y: (root.height - height) / 2
        width: 15
        height: 15
        radius: app.ui.radius
        color: root.checked ? Mpc.accent : Mpc.lin("#1A1A1A")
        border.width: 1
        border.color: root.activeFocus ? Mpc.accent : Mpc.lin("#4A4A4A")

        Text {
            anchors.centerIn: parent
            text: "✓"
            visible: root.checked
            color: Mpc.lin("#101010")
            font.pixelSize: 12
            font.bold: true
        }
    }
}
