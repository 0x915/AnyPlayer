import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"
import "../theme/Theme.js" as Theme

Item {
    id: root

    Rectangle {
        anchors.fill: parent
        color: Theme.bg
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.spacingL
        spacing: Theme.spacingM

        RowLayout {
            Layout.fillWidth: true
            Text {
                text: qsTr("关于")
                color: Theme.text
                font.pixelSize: Theme.fontXL
                font.weight: Font.DemiBold
            }
            Item { Layout.fillWidth: true }
            CpapButton {
                text: qsTr("返回")
                onClicked: app.back()
            }
        }

        Text {
            text: "cpAnyPlayer " + Qt.application.version
            color: Theme.text
            font.pixelSize: Theme.fontL
        }

        Text {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: qsTr("交互面：Qt 6 / QML。输入、文本输入、焦点与无障碍由框架统一。\n效果面：libmpv（可选）。解码、渲染、音频输出按平台独立适配。")
            color: Theme.textDim
            font.pixelSize: Theme.fontM
        }

        Rectangle {
            Layout.fillWidth: true
            height: 1
            color: "#2E323A"
        }

        Text {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: qsTr("许可：本项目以 LGPL-2.1-or-later 发布。Qt 以 LGPLv3 动态链接；libmpv 以 LGPL-2.1-or-later 动态链接；SDL3 为 zlib 许可。")
            color: Theme.textDim
            font.pixelSize: Theme.fontS
        }

        Item { Layout.fillHeight: true }
    }
}
