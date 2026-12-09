import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../theme/MpcTheme.js" as Mpc

// 位置导航列表：收藏 / 常用位置 / 磁盘 / 网络位置（分组由 C++ 模型的 section 角色给出）。
// 宽屏时作为左侧导航栏，竖屏时放进「位置」抽屉。
Item {
    id: root

    property var model: null
    property string currentPath: ""

    signal navigate(string path)
    signal addShareRequested()
    signal removePlace(string path, string kind)

    function isCurrent(p) {
        return root.currentPath.length > 0 && p && p.length > 0
               && p.toLowerCase() === root.currentPath.toLowerCase()
    }

    ListView {
        id: list
        anchors.fill: parent
        clip: true
        model: root.model
        section.property: "section"
        section.criteria: ViewSection.FullString
        section.delegate: Item {
            width: list.width
            height: 26
            Text {
                anchors.left: parent.left
                anchors.leftMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                text: section
                color: Mpc.textDim
                font.pixelSize: Mpc.fontSmallPx
            }
        }

        footer: Item {
            width: list.width
            height: 36
            ToolChip {
                anchors.left: parent.left
                anchors.leftMargin: 6
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("＋ 网络位置")
                toolTip: qsTr("添加网络共享（\\\\服务器\\共享 或 smb://）")
                onClicked: root.addShareRequested()
            }
        }

        delegate: Rectangle {
            id: placeRow

            required property string name
            required property string path
            required property string kind
            required property string subtitle
            required property bool removable

            width: list.width
            height: placeRow.subtitle.length > 0 ? 40 : 30
            radius: app.ui.radius
            color: root.isCurrent(placeRow.path) ? Mpc.highlight
                                                 : (placeHover.hovered ? Mpc.faceHover : "transparent")

            HoverHandler { id: placeHover }

            MouseArea {
                anchors.fill: parent
                onClicked: root.navigate(placeRow.path)
            }

            Column {
                anchors.left: parent.left
                anchors.leftMargin: 10
                anchors.right: removeChip.left
                anchors.rightMargin: 4
                anchors.verticalCenter: parent.verticalCenter
                spacing: 1

                Text {
                    width: parent.width
                    text: placeRow.name
                    color: root.isCurrent(placeRow.path) ? Mpc.highlightText : Mpc.text
                    font.pixelSize: Mpc.fontPx
                    elide: Text.ElideMiddle
                }
                Text {
                    width: parent.width
                    visible: placeRow.subtitle.length > 0
                    text: placeRow.subtitle
                    color: root.isCurrent(placeRow.path) ? Mpc.lin("#CFE1F5") : Mpc.textDim
                    font.pixelSize: Mpc.fontSmallPx
                    elide: Text.ElideMiddle
                }
            }

            ToolChip {
                id: removeChip
                visible: placeRow.removable && (placeHover.hovered || app.hasTouch)
                anchors.right: parent.right
                anchors.rightMargin: 4
                anchors.verticalCenter: parent.verticalCenter
                text: "✕"
                toolTip: placeRow.kind === "share" ? qsTr("移除网络位置") : qsTr("取消收藏")
                onClicked: root.removePlace(placeRow.path, placeRow.kind)
            }
        }
    }
}
