import QtQuick
import QtQuick.Layouts
import "../../theme/MpcTheme.js" as Mpc

// 选项行：左标签 + 右侧控件（放在 RowLayout 中，控件可用 Layout.fillWidth）。
Item {
    id: root

    property string label
    property int labelWidth: 132
    default property alias content: row.data

    implicitHeight: Math.max(app.hasTouch ? 36 : 26, row.implicitHeight)
    width: parent ? parent.width : 0

    Text {
        id: labelText
        width: Math.min(root.labelWidth, root.width * 0.45)
        anchors.verticalCenter: parent.verticalCenter
        text: root.label
        color: Mpc.text
        font.pixelSize: Mpc.fontPx
        elide: Text.ElideRight
    }

    RowLayout {
        id: row
        anchors.left: labelText.right
        anchors.leftMargin: 8
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        spacing: 8
    }
}
