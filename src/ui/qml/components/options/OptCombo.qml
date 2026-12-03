import QtQuick
import QtQuick.Controls
import "../../theme/MpcTheme.js" as Mpc

// 与草稿对象双向绑定的下拉框。
// draft 为草稿 QtObject，key 为属性名，values 为取值列表（显示文本与取值相同）。
ComboBox {
    id: root

    property var draft
    property string key
    property var values: []
    property var labels: []
    property bool readOnly: false

    implicitHeight: app.hasTouch ? 38 : 28
    implicitWidth: 200
    font.pixelSize: Mpc.fontPx
    enabled: !readOnly
    model: values

    Binding {
        target: root
        property: "currentIndex"
        value: {
            if (!root.draft) return 0
            const idx = root.values.indexOf(root.draft[root.key])
            return idx < 0 ? 0 : idx
        }
    }

    onActivated: {
        if (!root.draft || root.readOnly) return
        const v = root.values[index]
        if (root.draft[root.key] !== v) {
            root.draft[root.key] = v
            root.draft.touch()
        }
    }

    palette.window: "#1A1A1A"
    palette.windowText: Mpc.text
    palette.text: Mpc.text
    palette.buttonText: Mpc.text
    palette.button: "#1A1A1A"
    palette.mid: Mpc.border
    palette.highlight: Mpc.highlight
    palette.highlightedText: Mpc.highlightText

    background: Rectangle {
        color: "#1A1A1A"
        radius: 4
        border.width: 1
        border.color: root.activeFocus ? Mpc.accent : Mpc.border
    }

    contentItem: Text {
        leftPadding: 8
        text: root.displayText
        color: root.enabled ? Mpc.text : Mpc.textDisabled
        font: root.font
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    displayText: labels.length > currentIndex ? labels[currentIndex] : currentText

    indicator: Text {
        x: root.width - width - 8
        y: (root.height - height) / 2
        text: "▾"
        color: Mpc.textDim
        font.pixelSize: 10
    }

    delegate: ItemDelegate {
        id: item

        width: root.width
        highlighted: root.highlightedIndex === index
        implicitHeight: app.hasTouch ? 38 : 28
        padding: 0

        contentItem: Text {
            leftPadding: 8
            text: root.labels.length > index ? root.labels[index] : modelData
            color: item.highlighted ? Mpc.highlightText : Mpc.text
            font.pixelSize: Mpc.fontPx
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }

        background: Rectangle {
            color: item.highlighted ? Mpc.highlight : "transparent"
        }
    }

    popup.popupType: (app.windowChromeAvailable && !app.embeddedUi) ? Popup.Window : Popup.Item
    popup.background: Rectangle {
        implicitWidth: root.width
        color: Mpc.menuBg
        radius: 4
        border.width: 1
        border.color: Mpc.border
    }
}
