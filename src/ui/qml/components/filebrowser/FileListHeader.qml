import QtQuick
import QtQuick.Layouts
import "../../theme/MpcTheme.js" as Mpc

// 文件列表的列标题：与 FileRow 的固定宽度列对齐，点击「名称/类型/大小/修改时间」切换排序。
//
// 列宽必须与 FileRow 保持一致：
//   图标 14 · 名称(填充) · 所在目录 110 · 类型 46 · 大小 76 · 修改时间 112 · 收藏槽 28
// 分组子项数徽标在 FileRow 里位于名称填充区，不会影响右侧固定列。
Item {
    id: root

    property bool typeColumn: true
    property bool sizeColumn: true
    property bool modifiedColumn: true
    property bool parentColumn: true
    /// 递归搜索结果时才显示「所在目录」列
    property bool showParent: false

    property string sortField: "name"
    property bool sortDescending: false

    readonly property bool parentVisible: showParent && parentColumn && width > 380
    readonly property bool typeVisible: typeColumn && width > 400
    readonly property bool sizeVisible: sizeColumn && width > 320
    readonly property bool modifiedVisible: modifiedColumn && width > 520

    signal sortRequested(string field)

    implicitHeight: 24

    function sortMark(field) {
        if (root.sortField !== field)
            return ""
        return root.sortDescending ? " ↓" : " ↑"
    }

    Rectangle {
        anchors.fill: parent
        color: Mpc.panelHeader
    }

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 1
        color: Mpc.border
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 8
        anchors.rightMargin: 8
        spacing: 6

        Item {
            Layout.preferredWidth: 14
            Layout.fillHeight: true
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            Text {
                anchors.fill: parent
                text: qsTr("名称") + root.sortMark("name")
                color: Mpc.textDim
                font.pixelSize: Mpc.fontSmallPx
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
            }

            MouseArea {
                anchors.fill: parent
                onClicked: root.sortRequested("name")
            }
        }

        Item {
            visible: root.parentVisible
            Layout.preferredWidth: 110
            Layout.fillHeight: true

            Text {
                anchors.fill: parent
                text: qsTr("所在目录")
                color: Mpc.textDim
                font.pixelSize: Mpc.fontSmallPx
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
            }
        }

        Item {
            visible: root.typeVisible
            Layout.preferredWidth: 46
            Layout.fillHeight: true

            Text {
                anchors.fill: parent
                text: qsTr("类型") + root.sortMark("type")
                color: Mpc.textDim
                font.pixelSize: Mpc.fontSmallPx
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
            }

            MouseArea {
                anchors.fill: parent
                onClicked: root.sortRequested("type")
            }
        }

        Item {
            visible: root.sizeVisible
            Layout.preferredWidth: 76
            Layout.fillHeight: true

            Text {
                anchors.fill: parent
                text: qsTr("大小") + root.sortMark("size")
                color: Mpc.textDim
                font.pixelSize: Mpc.fontSmallPx
                horizontalAlignment: Text.AlignRight
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
            }

            MouseArea {
                anchors.fill: parent
                onClicked: root.sortRequested("size")
            }
        }

        Item {
            visible: root.modifiedVisible
            Layout.preferredWidth: 112
            Layout.fillHeight: true

            Text {
                anchors.fill: parent
                text: qsTr("修改时间") + root.sortMark("modified")
                color: Mpc.textDim
                font.pixelSize: Mpc.fontSmallPx
                horizontalAlignment: Text.AlignRight
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
            }

            MouseArea {
                anchors.fill: parent
                onClicked: root.sortRequested("modified")
            }
        }

        Item {
            Layout.preferredWidth: 28
            Layout.fillHeight: true
        }
    }
}
