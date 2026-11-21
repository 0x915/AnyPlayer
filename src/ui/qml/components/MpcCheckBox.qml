import QtQuick
import QtQuick.Controls
import "../theme/MpcTheme.js" as Mpc

CheckBox {
    id: root

    font.pixelSize: Mpc.fontPx
    spacing: 6
    implicitHeight: 20

    contentItem: Text {
        text: root.text
        font: root.font
        color: root.enabled ? Mpc.text : Mpc.textDisabled
        leftPadding: root.indicator.width + root.spacing
        verticalAlignment: Text.AlignVCenter
    }

    indicator: Rectangle {
        id: box
        x: 0
        y: (root.height - height) / 2
        width: 13
        height: 13
        color: "#FFFFFF"
        border.width: 1
        border.color: root.activeFocus ? Mpc.highlight : "#7A7A7A"

        Text {
            anchors.centerIn: parent
            text: "✓"
            visible: root.checked
            color: Mpc.text
            font.pixelSize: 11
        }
    }
}
