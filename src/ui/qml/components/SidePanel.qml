import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Cpap 1.0
import "../components"
import "../theme/MpcTheme.js" as Mpc

// 右侧面板：纯容器，调用方通过默认属性往里放内容
Rectangle {
    id: root

    property string title: qsTr("播放列表")
    default property alias content: body.data

    signal closeRequested()

    color: Mpc.panel

    Rectangle {
        width: 1
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        color: Mpc.border
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 36
            color: Mpc.panelHeader

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 6
                spacing: 4

                Text {
                    Layout.fillWidth: true
                    text: root.title
                    color: Mpc.text
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }

                MpcIconButton {
                    iconSource: "qrc:/icons/close.svg"
                    toolTip: qsTr("收起面板")
                    implicitWidth: 26
                    implicitHeight: 26
                    onClicked: root.closeRequested()
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: Mpc.border
        }

        Item {
            id: body
            Layout.fillWidth: true
            Layout.fillHeight: true
        }
    }

    // 侧栏输入槽（内容自行处理；未来可绑定列表滚动/右键菜单）
    InputScope {
        anchors.fill: parent
        scopeId: "sidepanel"
        capturesPointer: false
    }
}
