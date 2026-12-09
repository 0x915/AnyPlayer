import QtQuick
import QtQuick.Controls
import "../theme/MpcTheme.js" as Mpc

ComboBox {
    id: root

    implicitHeight: app.hasTouch ? 38 : 28
    implicitWidth: 180
    font.pixelSize: Mpc.fontPx

    palette.window: Mpc.lin("#1A1A1A")
    palette.windowText: Mpc.text
    palette.text: Mpc.text
    palette.buttonText: Mpc.text
    palette.button: Mpc.lin("#1A1A1A")
    palette.mid: Mpc.border
    palette.highlight: Mpc.highlight
    palette.highlightedText: Mpc.highlightText

    background: Rectangle {
        color: Mpc.lin("#1A1A1A")
        radius: app.ui.radius
        border.width: 1
        border.color: root.activeFocus ? Mpc.accent : Mpc.border
    }

    contentItem: Text {
        leftPadding: 8
        text: root.displayText
        color: Mpc.text
        font: root.font
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    indicator: Text {
        x: root.width - width - 8
        y: (root.height - height) / 2
        text: "▾"
        color: Mpc.textDim
        font.pixelSize: 10
    }
}
